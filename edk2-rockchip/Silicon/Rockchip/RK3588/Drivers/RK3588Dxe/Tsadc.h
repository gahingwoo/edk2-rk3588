/** @file
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef __RK3588DXE_TSADC_H__
#define __RK3588DXE_TSADC_H__

BOOLEAN
EFIAPI
TsadcInit (
  IN INT32  Threshold
  );

BOOLEAN
EFIAPI
TsadcArmTshut (
  VOID
  );

/**
  The thermal zone options of an ACPI OS: PCD defaults where the setup
  variable is missing or out of range.
**/
VOID
EFIAPI
SetupThermalVariables (
  VOID
  );

#endif // __RK3588DXE_TSADC_H__
