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

/**
  Give the port on PHY Id up for good, for USB disk mode: no more polling,
  HPD low, the AUX bias off.  The FUSB302 and VBUS are the caller's then,
  until the reset.  Nothing to do when the port is not managed here (the
  "USB-C DisplayPort" option is off).

  @retval EFI_ACCESS_DENIED  DisplayPort runs on the port, which may be the
                             screen in use.  Nothing changed.
**/
EFI_STATUS
UsbcDpRelease (
  IN UINT32  Id
  );

//
// UsbDpPhyDxe.c, for USB disk mode
//

/**
  Set PHY Id up from its reset for USB3 beside two idle DP lanes, whatever
  ran before, and open the U3 port.

  @retval EFI_DEVICE_ERROR  The PLL did not lock; the U3 port is off and the
                            controller can still do USB 2.
**/
EFI_STATUS
UsbDpPhyDeviceModeOn (
  IN UINT32               Id,
  IN CONST UDP_TYPEC_MAP  *Map
  );

/**
  The U3 port off, and the PHY in reset.
**/
VOID
UsbDpPhyDeviceModeOff (
  IN UINT32  Id
  );

/**
  Tell the controller through the USB 2 PHY that VBUS is there, or not.
**/
VOID
UsbDpPhySetVbusValid (
  IN UINT32   Id,
  IN BOOLEAN  Valid
  );

//
// UsbDevicePort.c
//

/**
  Offer PHY 0's USB-C port to USB disk mode, if the image has that mode and
  the board has the port.
**/
VOID
UsbDevicePortInstall (
  VOID
  );

#endif // USBC_DP_H_
