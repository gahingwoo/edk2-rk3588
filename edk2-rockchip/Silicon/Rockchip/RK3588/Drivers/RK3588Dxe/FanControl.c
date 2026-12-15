/** @file
 *
 *  Copyright (c) 2023, Molly Sophia <mollysophia379@gmail.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/DebugLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <VarStoreData.h>

#include <Library/RockchipPlatformLib.h>
#include "RK3588DxeFormSetGuid.h"
#include "FanControl.h"

/*
 * A board with PcdAcpiFanControlSupported has "Fan Mode" in place of
 * "On-board Fan" and "Fan Speed".  The firmware runs the fan at 100% in
 * every mode but Off, which holds it at 0%; in Performance, Balanced and
 * Quiet the board's fan SSDT (AcpiPlatformDxe installs it) then lets the OS
 * turn it off and on again from a thermal zone.  The fan is left as set
 * after ExitBootServices on purpose.  Off is for a board with enough
 * passive cooling: _CRT and the TSADC hardware reset still protect it.
 */
STATIC
VOID
ApplyFanMode (
  VOID
  )
{
  PwmFanIoSetup ();

  if (PcdGet8 (PcdAcpiFanControl) == ACPI_FAN_MODE_OFF) {
    PwmFanSetSpeed (0);
    DEBUG ((DEBUG_INFO, "RK3588Dxe: cooling fan held at 0%% (Fan Mode: Off)\n"));
    return;
  }

  PwmFanSetSpeed (100);
  DEBUG ((DEBUG_INFO, "RK3588Dxe: cooling fan on, full speed (Fan Mode %u)\n", PcdGet8 (PcdAcpiFanControl)));
}

VOID
EFIAPI
ApplyCoolingFanVariables (
  VOID
  )
{
  UINT32  Var32;

  if (FixedPcdGetBool (PcdAcpiFanControlSupported)) {
    ApplyFanMode ();
    return;
  }

  Var32 = PcdGet32 (PcdCoolingFanState);

  if (Var32 == COOLING_FAN_STATE_ENABLED) {
    Var32 = PcdGet32 (PcdCoolingFanSpeed);
    PwmFanIoSetup ();
    PwmFanSetSpeed (Var32);
  }
}

VOID
EFIAPI
SetupCoolingFanVariables (
  VOID
  )
{
  UINTN       Size;
  UINT32      Var32;
  UINT8       Var8;
  EFI_STATUS  Status;

  if (FixedPcdGetBool (PcdAcpiFanControlSupported)) {
    Size   = sizeof (Var8);
    Status = gRT->GetVariable (
                    L"AcpiFanControl",
                    &gRK3588DxeFormSetGuid,
                    NULL,
                    &Size,
                    &Var8
                    );
    if (EFI_ERROR (Status) || (Var8 > ACPI_FAN_MODE_MAX)) {
      Status = PcdSet8S (PcdAcpiFanControl, FixedPcdGet8 (PcdAcpiFanControlDefault));
      ASSERT_EFI_ERROR (Status);
    }

    return;
  }

  Size = sizeof (UINT32);

  Status = gRT->GetVariable (
                  L"CoolingFanState",
                  &gRK3588DxeFormSetGuid,
                  NULL,
                  &Size,
                  &Var32
                  );
  if (EFI_ERROR (Status)) {
    Status = PcdSet32S (PcdCoolingFanState, 1);
    ASSERT_EFI_ERROR (Status);
  }

  Status = gRT->GetVariable (
                  L"CoolingFanSpeed",
                  &gRK3588DxeFormSetGuid,
                  NULL,
                  &Size,
                  &Var32
                  );
  if (EFI_ERROR (Status)) {
    Status = PcdSet32S (PcdCoolingFanSpeed, FAN_PERCENTAGE_DEFAULT);
    ASSERT_EFI_ERROR (Status);
  }
}
