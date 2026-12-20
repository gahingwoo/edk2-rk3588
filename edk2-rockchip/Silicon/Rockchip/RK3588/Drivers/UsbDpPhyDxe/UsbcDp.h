/** @file
 *
 *  Between UsbDpPhyDxe.c (the PHY) and UsbcDp.c (the USB-C port: FUSB302,
 *  orientation, DisplayPort Alt Mode, hot-plug, ExitBootServices).
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef USBC_DP_H_
#define USBC_DP_H_

#include <Uefi/UefiBaseType.h>

#include "UsbDpTypecMap.h"

#define USBDP_PHY_HPD_RELEASED  0   // VO0 GRF bits 11:10 = 00, the reset value
#define USBDP_PHY_HPD_LOW       1   // 01: forced low
#define USBDP_PHY_HPD_HIGH      2   // 11: forced high

//
// UsbDpPhyDxe.c
//
EFI_STATUS
UsbDpPhyTypecSetup (
  IN UINT32               Id,
  IN CONST UDP_TYPEC_MAP  *Map,
  IN UINT32               Usb3State
  );

VOID
UsbDpPhyTypecApply (
  IN UINT32               Id,
  IN CONST UDP_TYPEC_MAP  *Map
  );

VOID
UsbDpPhySetHpd (
  IN UINT32  Id,
  IN UINT32  Hpd
  );

BOOLEAN
UsbDpPhyDpPowerOn (
  IN UINT32  Id
  );

BOOLEAN
UsbDpPhyDpState (
  IN  UINT32  Id,
  OUT UINT32  *PmaLaneMuxEn,
  OUT UINT32  *GrfCon,
  OUT UINT32  *DpRstn
  );

/**
  The DP controller of PHY Id left to an OS display driver: PD_VO0 on, its
  clocks open, clk_aux16m at 16 MHz, its reset released (ExitBootServices).
**/
VOID
UsbDpPhyDpControllerForOs (
  IN UINT32  Id
  );

//
// UsbcDp.c
//

/**
  Set up USBDP PHY Id for the board's USB-C port, if it has one and the
  "USB-C DisplayPort" option is on.

  @retval EFI_SUCCESS      The PHY is set up (UsbDpPhyTypecSetup).
  @retval EFI_UNSUPPORTED  Not a managed port: the caller sets the PHY up
                           with the fixed lane mapping, as before.
**/
EFI_STATUS
UsbcDpInit (
  IN UINT32  Id,
  IN UINT32  Usb3State
  );

#endif // USBC_DP_H_
