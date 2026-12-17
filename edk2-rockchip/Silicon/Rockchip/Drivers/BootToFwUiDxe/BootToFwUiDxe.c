/** @file
 *
 *  "Restart into UEFI firmware settings" from an OS (Windows: shutdown /r /fw,
 *  Settings > Recovery > Advanced startup > UEFI Firmware Settings).
 *
 *  The OS reads OsIndicationsSupported (BdsDxe sets it, BS+RT, with
 *  EFI_OS_INDICATIONS_BOOT_TO_FW_UI when the boot manager menu exists),
 *  reads OsIndications, sets the bit in it, and resets.  BdsDxe and the OS
 *  picker then go to the front page and clear the bit.  Two things stood in
 *  the way on these boards:
 *
 *  1. OsIndications did not exist until something wrote it, and Windows
 *     reads it before setting the bit: "The system could not find the
 *     environment option that was entered" (ERROR_ENVVAR_NOT_FOUND) is the
 *     answer to a missing variable.  It is created here, 0, NV+BS+RT.
 *
 *  2. Without SPI NOR the variable store lives on the boot disk.  A write
 *     an OS makes at runtime only reaches the store's copy in DRAM (the
 *     disk is the OS's), and Windows resets through PSCI, after which the
 *     store is loaded from the disk again: the bit is lost.  So the
 *     runtime SetVariable is wrapped: when OsIndications is written with
 *     the bit set, a magic value is also put in a register that keeps its
 *     contents across a warm reset (PcdBootToFwUiFlagRegister; on RK3588
 *     PMU0_GRF_OS_REG8, the Rockchip boot mode register, whose own values
 *     are left alone).  At the next boot this driver finds the magic,
 *     clears it, and sets the bit in OsIndications before BDS looks.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Guid/GlobalVariable.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

//
// "FWUI".  The Rockchip boot mode values (0x5242C3xx, 0xEF08A53C) differ.
//
#define BOOT_TO_FW_UI_MAGIC  0x49555746U

//
// One diagnostic register, the one after the flag register (on RK3588
// PMU0_GRF_OS_REG9; TF-A and the SPL do not use it), to tell from the next
// boot which step of an OS request failed:
//
//   written at boot (boot services, physical address)
//     0xB0070000                    "the firmware was here"
//   rewritten by the SetVariable wrapper, at runtime, through the address
//   converted at SetVirtualAddressMap and never otherwise
//     0xC0DE0000                    tag
//     | bit 15                      OsIndications was written
//     | bits 14:8                   low 7 bits of the status that write got
//     | bits 7:0                    runtime SetVariable calls (saturating)
//
// Read back at the next boot: 0xC0DE... means the wrapper ran under the OS
// and the register survived the reset; 0xB007... means it survived but no
// runtime SetVariable went through the wrapper; anything else means the
// register lost its value (its power-on contents are not 0).
//
#define DIAG_REGISTER        4
#define DIAG_BOOT_TAG        0xB0070000U
#define DIAG_RUNTIME_TAG     0xC0DE0000U
#define DIAG_OSIND           BIT15

STATIC EFI_SET_VARIABLE  mOriginalSetVariable;
STATIC UINTN             mFlagRegister;
STATIC EFI_EVENT         mVirtualAddressChangeEvent;
STATIC EFI_EVENT         mReadyToBootEvent;

STATIC
EFI_STATUS
EFIAPI
BootToFwUiSetVariable (
  IN  CHAR16    *VariableName,
  IN  EFI_GUID  *VendorGuid,
  IN  UINT32    Attributes,
  IN  UINTN     DataSize,
  IN  VOID      *Data
  )
{
  EFI_STATUS  Status;
  UINT64      Value;

  UINT32      Diag;

  Status = mOriginalSetVariable (VariableName, VendorGuid, Attributes, DataSize, Data);

  //
  // Only an OS's write needs the register: at boot time the store reaches
  // the disk before any reset (RkFvbDxe).  At runtime mFlagRegister is the
  // address converted at SetVirtualAddressMap.
  //
  if (!EfiAtRuntime () || (mFlagRegister == 0)) {
    return Status;
  }

  Diag = MmioRead32 (mFlagRegister + DIAG_REGISTER);
  if ((Diag & 0xFFFF0000U) != DIAG_RUNTIME_TAG) {
    Diag = DIAG_RUNTIME_TAG;
  }

  Diag = (Diag & ~0xFFU) | MIN ((Diag & 0xFFU) + 1, 0xFFU);
  MmioWrite32 (mFlagRegister + DIAG_REGISTER, Diag);

  if ((VariableName == NULL) || (VendorGuid == NULL) ||
      !CompareGuid (VendorGuid, &gEfiGlobalVariableGuid) ||
      (StrCmp (VariableName, EFI_OS_INDICATIONS_VARIABLE_NAME) != 0))
  {
    return Status;
  }

  Diag = (Diag & ~0xFF00U) | DIAG_OSIND | (((UINT32)Status & 0x7FU) << 8);
  MmioWrite32 (mFlagRegister + DIAG_REGISTER, Diag);

  //
  // The request counts even when the store refused the write: the OS asked.
  //
  Value = 0;
  if ((Data != NULL) && (DataSize >= sizeof (UINT64))) {
    CopyMem (&Value, Data, sizeof (UINT64));
  }

  if ((Value & EFI_OS_INDICATIONS_BOOT_TO_FW_UI) != 0) {
    MmioWrite32 (mFlagRegister, BOOT_TO_FW_UI_MAGIC);
  } else if (MmioRead32 (mFlagRegister) == BOOT_TO_FW_UI_MAGIC) {
    MmioWrite32 (mFlagRegister, 0);
  }

  return Status;
}

STATIC
VOID
EFIAPI
BootToFwUiVirtualAddressChange (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EfiConvertPointer (0x0, (VOID **)&mOriginalSetVariable);
  if (mFlagRegister != 0) {
    EfiConvertPointer (0x0, (VOID **)&mFlagRegister);
  }
}

/**
  What the OS will find: logged at ReadyToBoot, so that a missing or
  incomplete OsIndicationsSupported shows on serial.
**/
STATIC
VOID
EFIAPI
BootToFwUiReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;
  UINT64      Supported;
  UINT64      Indications;
  UINT32      AttrSupported;
  UINT32      AttrIndications;
  UINTN       Size;

  gBS->CloseEvent (Event);

  Supported     = 0;
  AttrSupported = 0;
  Size          = sizeof (Supported);
  Status        = gRT->GetVariable (EFI_OS_INDICATIONS_SUPPORT_VARIABLE_NAME, &gEfiGlobalVariableGuid, &AttrSupported, &Size, &Supported);
  DEBUG ((
    DEBUG_INFO,
    "BootToFwUi: OsIndicationsSupported %r, 0x%Lx, attributes 0x%x%a\n",
    Status,
    Supported,
    AttrSupported,
    ((Supported & EFI_OS_INDICATIONS_BOOT_TO_FW_UI) != 0) ? ", boot to firmware UI offered" : ", boot to firmware UI NOT offered"
    ));

  Indications     = 0;
  AttrIndications = 0;
  Size            = sizeof (Indications);
  Status          = gRT->GetVariable (EFI_OS_INDICATIONS_VARIABLE_NAME, &gEfiGlobalVariableGuid, &AttrIndications, &Size, &Indications);
  DEBUG ((DEBUG_INFO, "BootToFwUi: OsIndications %r, 0x%Lx, attributes 0x%x\n", Status, Indications, AttrIndications));
}

/**
  At boot: a request an OS left in the register becomes the bit in
  OsIndications; and OsIndications exists, so that an OS can read it.
**/
STATIC
VOID
BootToFwUiAtBoot (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT64      Indications;
  UINT32      Attributes;
  UINTN       Size;
  BOOLEAN     Requested;

  Requested = FALSE;
  if (mFlagRegister != 0) {
    UINT32  Flag;
    UINT32  Diag;

    Flag = MmioRead32 (mFlagRegister);
    Diag = MmioRead32 (mFlagRegister + DIAG_REGISTER);
    DEBUG ((
      DEBUG_INFO,
      "BootToFwUi: at boot flag 0x%08x, diag 0x%08x: %a\n",
      Flag,
      Diag,
      ((Diag & 0xFFFF0000U) == DIAG_RUNTIME_TAG) ? "the wrapper ran under the OS and the register kept its value" :
      (((Diag & 0xFFFF0000U) == DIAG_BOOT_TAG) ? "the register kept its value, but no runtime SetVariable went through the wrapper" :
       "the register lost its value (power-on, or a reset that clears it)")
      ));
    if ((Diag & 0xFFFF0000U) == DIAG_RUNTIME_TAG) {
      DEBUG ((
        DEBUG_INFO,
        "BootToFwUi: last OS session: %u runtime SetVariable, OsIndications %a (status low bits 0x%x)\n",
        Diag & 0xFF,
        ((Diag & DIAG_OSIND) != 0) ? "written" : "not written",
        (Diag >> 8) & 0x7F
        ));
    }

    MmioWrite32 (mFlagRegister + DIAG_REGISTER, DIAG_BOOT_TAG);

    if (Flag == BOOT_TO_FW_UI_MAGIC) {
      MmioWrite32 (mFlagRegister, 0);
      Requested = TRUE;
    }
  }

  Indications = 0;
  Attributes  = 0;
  Size        = sizeof (Indications);
  Status      = gRT->GetVariable (EFI_OS_INDICATIONS_VARIABLE_NAME, &gEfiGlobalVariableGuid, &Attributes, &Size, &Indications);
  if (EFI_ERROR (Status) || (Size != sizeof (Indications))) {
    Indications = 0;
  }

  if (Requested) {
    Indications |= EFI_OS_INDICATIONS_BOOT_TO_FW_UI;
  }

  if (Requested || (Status == EFI_NOT_FOUND)) {
    Status = gRT->SetVariable (
                    EFI_OS_INDICATIONS_VARIABLE_NAME,
                    &gEfiGlobalVariableGuid,
                    EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                    sizeof (Indications),
                    &Indications
                    );
    DEBUG ((
      DEBUG_INFO,
      "BootToFwUi: %a, OsIndications = 0x%Lx: %r\n",
      Requested ? "the OS asked for the firmware settings before it reset" : "OsIndications created",
      Indications,
      Status
      ));
  }
}

EFI_STATUS
EFIAPI
BootToFwUiDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  UINTN                            Page;
  EFI_TPL                          Tpl;
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  Descriptor;

  mFlagRegister = (UINTN)PcdGet64 (PcdBootToFwUiFlagRegister);

  if (mFlagRegister != 0) {
    //
    // The register is used at runtime: its page has to be in the OS's map.
    // Another driver may have added the space already; then only the
    // runtime attribute is set.
    //
    Page   = mFlagRegister & ~(UINTN)EFI_PAGE_MASK;
    Status = gDS->AddMemorySpace (EfiGcdMemoryTypeMemoryMappedIo, Page, EFI_PAGE_SIZE, EFI_MEMORY_UC | EFI_MEMORY_RUNTIME);
    if (EFI_ERROR (Status) && (Status != EFI_ACCESS_DENIED)) {
      DEBUG ((DEBUG_WARN, "BootToFwUi: AddMemorySpace 0x%lx: %r\n", (UINT64)Page, Status));
    }

    if (!EFI_ERROR (gDS->GetMemorySpaceDescriptor (Page, &Descriptor)) &&
        ((Descriptor.Capabilities & (EFI_MEMORY_UC | EFI_MEMORY_RUNTIME)) != (EFI_MEMORY_UC | EFI_MEMORY_RUNTIME)))
    {
      gDS->SetMemorySpaceCapabilities (Page, EFI_PAGE_SIZE, Descriptor.Capabilities | EFI_MEMORY_UC | EFI_MEMORY_RUNTIME);
    }

    Status = gDS->SetMemorySpaceAttributes (Page, EFI_PAGE_SIZE, EFI_MEMORY_UC | EFI_MEMORY_RUNTIME);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "BootToFwUi: register page 0x%lx not mapped for runtime (%r): OS requests are not kept\n", (UINT64)Page, Status));
      mFlagRegister = 0;
    }
  }

  BootToFwUiAtBoot ();

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  BootToFwUiReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &mReadyToBootEvent
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  BootToFwUiVirtualAddressChange,
                  NULL,
                  &gEfiEventVirtualAddressChangeGuid,
                  &mVirtualAddressChangeEvent
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Wrap SetVariable in the runtime services table (the variable driver
  // has put its own there: see the depex) and redo the table's CRC.
  //
  Tpl                  = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  mOriginalSetVariable = gRT->SetVariable;
  gRT->SetVariable     = BootToFwUiSetVariable;
  gRT->Hdr.CRC32       = 0;
  gBS->CalculateCrc32 (gRT, gRT->Hdr.HeaderSize, &gRT->Hdr.CRC32);
  gBS->RestoreTPL (Tpl);

  DEBUG ((DEBUG_INFO, "BootToFwUi: OS requests kept in 0x%lx across a reset\n", (UINT64)mFlagRegister));
  return EFI_SUCCESS;
}
