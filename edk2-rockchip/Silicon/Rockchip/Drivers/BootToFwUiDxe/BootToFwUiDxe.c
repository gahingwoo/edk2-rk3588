/** @file
 *
 *  "Restart into UEFI firmware settings" from an OS (Windows: shutdown /r /fw,
 *  Settings > Recovery > Advanced startup > UEFI Firmware Settings).
 *
 *  The OS reads OsIndicationsSupported (BdsDxe sets it, BS+RT, with
 *  EFI_OS_INDICATIONS_BOOT_TO_FW_UI when the boot manager menu exists),
 *  reads OsIndications, sets the bit in it and resets.  At the next boot the
 *  OS picker steps aside (WbpPickerShown) and BdsDxe clears the bit and
 *  starts the front page.
 *
 *  OsIndications did not exist until something wrote it, and Windows reads
 *  it before it sets the bit: "The system could not find the environment
 *  option that was entered" (203, ERROR_ENVVAR_NOT_FOUND).  This driver
 *  creates it at boot, 0, NV+BS+RT, and logs both variables at ReadyToBoot.
 *
 *  What it cannot do on a board whose variable store is on the boot disk:
 *  keep a request the OS makes at runtime.  The OS's write only reaches the
 *  store's copy in DRAM (the disk is the OS's), the OS resets through PSCI,
 *  and the next boot loads the store from the disk again.  Carrying the
 *  request over the reset in a register did not work on the TaishanPi 4M:
 *  PMU0 GRF is cleared by TF-A's first global reset, and the PMU1 GRF OS
 *  registers, which that reset keeps, are all written again early in boot
 *  (before DXE, most likely by the DDR init, which leaves the DRAM size in
 *  OS_REG2..5): after the reset OS_REG0..7 read exactly their power-on
 *  values.  The ways left are in the commit that left this driver in this
 *  state: a reset that keeps a register (TF-A's second global reset) or a
 *  save of it before the DDR init, a mailbox in DRAM, or variables that an
 *  OS writes at runtime reaching the disk store.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Guid/GlobalVariable.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

/**
  What the OS will find: logged at ReadyToBoot.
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
  UINT64      Value;
  UINT32      Attributes;
  UINTN       Size;

  gBS->CloseEvent (Event);

  Value      = 0;
  Attributes = 0;
  Size       = sizeof (Value);
  Status     = gRT->GetVariable (EFI_OS_INDICATIONS_SUPPORT_VARIABLE_NAME, &gEfiGlobalVariableGuid, &Attributes, &Size, &Value);
  DEBUG ((
    DEBUG_INFO,
    "BootToFwUi: OsIndicationsSupported %r, 0x%Lx, attributes 0x%x%a\n",
    Status,
    Value,
    Attributes,
    ((Value & EFI_OS_INDICATIONS_BOOT_TO_FW_UI) != 0) ? ", boot to firmware UI offered" : ", boot to firmware UI NOT offered"
    ));

  Value      = 0;
  Attributes = 0;
  Size       = sizeof (Value);
  Status     = gRT->GetVariable (EFI_OS_INDICATIONS_VARIABLE_NAME, &gEfiGlobalVariableGuid, &Attributes, &Size, &Value);
  DEBUG ((DEBUG_INFO, "BootToFwUi: OsIndications %r, 0x%Lx, attributes 0x%x\n", Status, Value, Attributes));
}

EFI_STATUS
EFIAPI
BootToFwUiDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  UINT64      Value;
  UINTN       Size;
  EFI_EVENT   Event;

  Size   = sizeof (Value);
  Status = gRT->GetVariable (EFI_OS_INDICATIONS_VARIABLE_NAME, &gEfiGlobalVariableGuid, NULL, &Size, &Value);
  if (Status == EFI_NOT_FOUND) {
    Value  = 0;
    Status = gRT->SetVariable (
                    EFI_OS_INDICATIONS_VARIABLE_NAME,
                    &gEfiGlobalVariableGuid,
                    EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                    sizeof (Value),
                    &Value
                    );
    DEBUG ((DEBUG_INFO, "BootToFwUi: OsIndications created, 0x0: %r\n", Status));
  }

  return gBS->CreateEventEx (
                EVT_NOTIFY_SIGNAL,
                TPL_CALLBACK,
                BootToFwUiReadyToBoot,
                NULL,
                &gEfiEventReadyToBootGuid,
                &Event
                );
}
