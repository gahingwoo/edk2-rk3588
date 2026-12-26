/** @file
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK3588DXE_VDEC_H_
#define RK3588DXE_VDEC_H_

BOOLEAN
EFIAPI
SettingDefaultChanged (
  IN CHAR16  *Marker,
  IN UINT8   Default
  );

VOID
EFIAPI
SetupVdecVariables (
  VOID
  );

VOID
EFIAPI
VdecPowerOn (
  VOID
  );

#endif // RK3588DXE_VDEC_H_
