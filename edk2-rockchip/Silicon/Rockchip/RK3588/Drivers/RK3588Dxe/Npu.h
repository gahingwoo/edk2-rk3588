/** @file
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK3588DXE_NPU_H_
#define RK3588DXE_NPU_H_

VOID
EFIAPI
SetupNpuVariables (
  VOID
  );

VOID
EFIAPI
NpuPowerOn (
  VOID
  );

VOID
EFIAPI
NpuRestoreRing (
  VOID
  );

VOID
EFIAPI
NpuRestoreRail (
  IN BOOLEAN  Final
  );

#endif // RK3588DXE_NPU_H_
