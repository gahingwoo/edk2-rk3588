/** @file
 *
 *  Variable writes an OS makes after ExitBootServices, on an eMMC store.
 *
 *  On SD/eMMC the variable store is a DRAM copy of the FIT's nvdata image
 *  and this driver writes it back to the medium during boot only.  After
 *  ExitBootServices the eMMC belongs to the OS's storage driver: a runtime
 *  service driving the controller would interleave its commands with the
 *  OS's.  Windows also resets through PSCI, never through ResetSystem(), so
 *  no firmware code runs between its last disk access and the reset.
 *
 *  TF-A does run there.  At ExitBootServices this file arms TF-A's flush
 *  (arm-trusted-firmware-patches/0010): TF-A snapshots the variable area,
 *  and at PSCI SYSTEM_RESET or SYSTEM_OFF writes the sectors the OS changed
 *  to the eMMC with its own polled driver, in place and highest first.  It
 *  leaves a marker in the last sector of the nvdata slot (the end of the FTW
 *  spare area, which nothing reads unless an FTW write was interrupted):
 *  what it did, and the wall-clock time of the flush.
 *
 *  The time is for boards without an RTC battery, where the clock is the
 *  virtual RTC (EmbeddedPkg VirtualRealTimeClockLib): wall-clock seconds at
 *  counter zero, kept in the variable RtcEpochSeconds, plus the counter.
 *  TF-A is given that epoch at ExitBootServices and again each time the OS
 *  sets the time (gRT->SetTime is wrapped), so the marker carries the time
 *  at the reset or power-off.  The next boot never lets the clock start
 *  earlier: it can only lag by how long the board was off.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <PiDxe.h>
#include <Library/ArmSmcLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/VariableWrite.h>

#include "RkFvbDxe.h"

//
// TF-A SiP calls (SMC64), arm-trusted-firmware-patches/0010.
//
#define RK_SIP_NVSTORE_ARM        0xC2000030
#define RK_SIP_NVSTORE_SET_EPOCH  0xC2000031
#define RK_NVSTORE_ARM_MAGIC      0x524B4E56     // "RKNV"
#define RK_NVSTORE_F_DIRTY        BIT0
#define RK_NVSTORE_F_TIME         BIT1

#define RK_NVSTORE_MARKER_SIG  0x31414654564E4B52ULL   // "RKNVTFA1"

typedef struct {
  UINT64    Signature;
  UINT32    Version;
  UINT32    Reason;      // 0 reset, 1 power off
  UINT32    Step;
  UINT32    Detail;
  UINT32    Written;
  UINT32    Candidates;
  UINT64    TimeFloor;   // wall-clock seconds at the flush, 0 = none
  UINT64    UptimeMs;
  UINT32    Check;       // FNV-1a 32 of the fields above
  UINT32    Reserved;
} RK_NVSTORE_MARKER;

//
// The virtual RTC's variable: EmbeddedPkg RealTimeClockRuntimeDxe's
// FILE_GUID, its gEfiCallerIdGuid.
//
STATIC CONST CHAR16  mRtcEpochName[] = L"RtcEpochSeconds";
STATIC EFI_GUID      mRtcEpochGuid   = {
  0xB336F62D, 0x4135, 0x4A55, { 0xAE, 0x4E, 0x49, 0x71, 0xBB, 0xF0, 0x88, 0x5D }
};

STATIC FVB_DEVICE         *mRtDev;
STATIC BOOLEAN            mRtBootDiskIsEmmc;
STATIC BOOLEAN            mRtArmed;
STATIC UINT64             mRtTimeFloor;
STATIC EFI_SET_TIME       mRtOrigSetTime;
STATIC EFI_EVENT          mRtExitBootServicesEvent;
STATIC VOID               *mRtVariableWriteRegistration;

STATIC
UINT32
RtFnv32 (
  IN CONST UINT8  *Data,
  IN UINTN        Length
  )
{
  UINT32  Hash;

  Hash = 0x811C9DC5;
  while (Length-- != 0) {
    Hash ^= *Data++;
    Hash *= 0x01000193;
  }

  return Hash;
}

STATIC
CONST CHAR8 *
RtStepText (
  IN UINT32  Step
  )
{
  switch (Step) {
    case 0x01: return "variable sectors written";
    case 0x02: return "no variable change, time floor only";
    case 0x03: return "refused, not an in-place change";
    case 0x04: return "refused, no FV header in DRAM";
    case 0x05: return "eMMC read failed";
    case 0x06: return "eMMC write or verify failed";
    default:   return "unknown";
  }
}

/**
  The driver's start, on SD/eMMC, before anything changes the buffer the SPL
  loaded: report the marker TF-A left at the last reset and erase it, here
  and (through the next NV dump) on the medium.
**/
VOID
RkFvbRtTakeMarker (
  IN FVB_DEVICE  *FlashInstance
  )
{
  RK_NVSTORE_MARKER  *Marker;
  UINT8              *Last;

  mRtDev = FlashInstance;

  Last   = (UINT8 *)FlashInstance->RegionBaseAddress + FlashInstance->FvbSize - 512;
  Marker = (RK_NVSTORE_MARKER *)Last;
  if (  (Marker->Signature != RK_NVSTORE_MARKER_SIG)
     || (Marker->Version != 1)
     || (Marker->Check != RtFnv32 (Last, OFFSET_OF (RK_NVSTORE_MARKER, Check))))
  {
    DEBUG ((DEBUG_INFO, "RkFvbRt: no TF-A flush marker from the last reset\n"));
    return;
  }

  DEBUG ((
    DEBUG_INFO,
    "RkFvbRt: last %a after %Lu ms: step 0x%02x (%a), %u of %u changed sectors written, detail %u, time floor %Lu\n",
    (Marker->Reason == 1) ? "power off" : "reset",
    Marker->UptimeMs,
    Marker->Step,
    RtStepText (Marker->Step),
    Marker->Written,
    Marker->Candidates,
    Marker->Detail,
    Marker->TimeFloor
    ));

  mRtTimeFloor = Marker->TimeFloor;

  SetMem (Last, 512, 0xFF);
  FlashInstance->DiskDataInvalidated = TRUE;
}

/**
  EndOfDxe: the store's disk was found; remember whether it is the eMMC.
**/
VOID
RkFvbRtSetBootDisk (
  IN BOOLEAN  IsEmmc
  )
{
  mRtBootDiskIsEmmc = IsEmmc;
}

/**
  Variable writes work: do not let the clock start before the floor.
**/
STATIC
VOID
EFIAPI
RtApplyTimeFloor (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;
  VOID        *Interface;
  UINT64      Freq;
  UINT64      Uptime;
  UINT64      FloorEpoch;
  UINTN       Epoch;
  UINTN       Size;
  UINT32      Attributes;

  Status = gBS->LocateProtocol (&gEfiVariableWriteArchProtocolGuid, NULL, &Interface);
  if (EFI_ERROR (Status)) {
    return;
  }

  gBS->CloseEvent (Event);

  Freq = GetPerformanceCounterProperties (NULL, NULL);
  if ((Freq == 0) || (mRtTimeFloor == 0)) {
    return;
  }

  Uptime = DivU64x64Remainder (GetPerformanceCounter (), Freq, NULL);
  if (mRtTimeFloor <= Uptime) {
    return;
  }

  FloorEpoch = mRtTimeFloor - Uptime;

  //
  // Only the virtual RTC keeps this variable; a board with a real RTC
  // never has it, and the floor does not apply there.
  //
  Size   = sizeof (Epoch);
  Status = gRT->GetVariable ((CHAR16 *)mRtcEpochName, &mRtcEpochGuid, &Attributes, &Size, &Epoch);
  if (EFI_ERROR (Status) || (Size != sizeof (Epoch))) {
    DEBUG ((DEBUG_INFO, "RkFvbRt: no %s, time floor not applied\n", mRtcEpochName));
    return;
  }

  if ((UINT64)Epoch >= FloorEpoch) {
    DEBUG ((DEBUG_INFO, "RkFvbRt: clock already at or past the floor (+%Lu s)\n", (UINT64)Epoch - FloorEpoch));
    return;
  }

  DEBUG ((DEBUG_INFO, "RkFvbRt: clock was %Lu s behind the last reset, moved forward\n", FloorEpoch - (UINT64)Epoch));

  Epoch  = (UINTN)FloorEpoch;
  Status = gRT->SetVariable (
                  (CHAR16 *)mRtcEpochName,
                  &mRtcEpochGuid,
                  EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                  sizeof (Epoch),
                  &Epoch
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RkFvbRt: cannot set %s: %r\n", mRtcEpochName, Status));
  }
}

/**
  gRT->SetTime from the OS: pass the virtual RTC's new epoch to TF-A, so the
  flush records the time the OS set.  Runtime: no boot services, no DEBUG().
**/
STATIC
EFI_STATUS
EFIAPI
RtSetTime (
  IN EFI_TIME  *Time
  )
{
  EFI_STATUS    Status;
  ARM_SMC_ARGS  Args;
  UINTN         Epoch;
  UINTN         Size;

  Status = mRtOrigSetTime (Time);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Size = sizeof (Epoch);
  if (  !EFI_ERROR (EfiGetVariable ((CHAR16 *)mRtcEpochName, &mRtcEpochGuid, NULL, &Size, &Epoch))
     && (Size == sizeof (Epoch)))
  {
    ZeroMem (&Args, sizeof (Args));
    Args.Arg0 = RK_SIP_NVSTORE_SET_EPOCH;
    Args.Arg1 = Epoch;
    ArmCallSmc (&Args);
  }

  return Status;
}

/**
  ExitBootServices: arm TF-A's flush.
**/
STATIC
VOID
EFIAPI
RtExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  ARM_SMC_ARGS  Args;
  UINTN         Epoch;
  UINTN         Size;

  if (mRtArmed || (mRtDev == NULL) || (mRtDev->DiskDevice == NULL) || !mRtBootDiskIsEmmc) {
    return;
  }

  //
  // Setup's "Save OS variable changes at reset" (variable NvStoreFlush):
  // off leaves TF-A unarmed, which is how a firmware without it behaves.
  //
  if (PcdGet8 (PcdNvStoreFlush) == 0) {
    DEBUG ((DEBUG_INFO, "RkFvbRt: saving OS variable writes at reset is off in setup\n"));
    return;
  }

  Size = sizeof (Epoch);
  if (  EFI_ERROR (gRT->GetVariable ((CHAR16 *)mRtcEpochName, &mRtcEpochGuid, NULL, &Size, &Epoch))
     || (Size != sizeof (Epoch)))
  {
    Epoch = 0;
  }

  ZeroMem (&Args, sizeof (Args));
  Args.Arg0 = RK_SIP_NVSTORE_ARM;
  Args.Arg1 = RK_NVSTORE_ARM_MAGIC;
  Args.Arg2 = RK_NVSTORE_F_TIME | (mRtDev->DiskDataInvalidated ? RK_NVSTORE_F_DIRTY : 0);
  Args.Arg3 = Epoch;
  Args.Arg4 = mRtDev->RegionBaseAddress;
  ArmCallSmc (&Args);

  if (Args.Arg0 != 0) {
    // SMC_UNK (-1) from a TF-A without the flush.
    DEBUG ((DEBUG_WARN, "RkFvbRt: TF-A cannot save OS variable writes (0x%lx); they will not persist\n", Args.Arg0));
    return;
  }

  mRtArmed = TRUE;

  if (Epoch != 0) {
    mRtOrigSetTime = gRT->SetTime;
    gRT->SetTime   = RtSetTime;
    gRT->Hdr.CRC32 = 0;
    gBS->CalculateCrc32 (gRT, gRT->Hdr.HeaderSize, &gRT->Hdr.CRC32);
  }
}

/**
  Driver entry, SD/eMMC store only.
**/
VOID
RkFvbRtInit (
  VOID
  )
{
  EFI_STATUS  Status;

  Status = gBS->CreateEvent (
                  EVT_SIGNAL_EXIT_BOOT_SERVICES,
                  TPL_NOTIFY,
                  RtExitBootServices,
                  NULL,
                  &mRtExitBootServicesEvent
                  );
  ASSERT_EFI_ERROR (Status);

  if (mRtTimeFloor != 0) {
    EfiCreateProtocolNotifyEvent (
      &gEfiVariableWriteArchProtocolGuid,
      TPL_CALLBACK,
      RtApplyTimeFloor,
      NULL,
      &mRtVariableWriteRegistration
      );
  }
}

VOID
RkFvbRtVirtualAddressChange (
  VOID
  )
{
  if (mRtOrigSetTime != NULL) {
    EfiConvertPointer (0x0, (VOID **)&mRtOrigSetTime);
  }
}
