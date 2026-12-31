/** @file
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK3588DXE_SDIO_WIFI_H_
#define RK3588DXE_SDIO_WIFI_H_

VOID
EFIAPI
SetupSdioWifiVariables (
  VOID
  );

VOID
EFIAPI
SdioWifiPowerOn (
  VOID
  );

/* For OsHandover.c: everything SdioWifiPowerOn () changed, back. */
VOID
EFIAPI
SdioWifiRestore (
  VOID
  );

#endif // RK3588DXE_SDIO_WIFI_H_
