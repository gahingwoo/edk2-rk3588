/** @file
 *
 *  "UsbDebug": a UINT32 bit mask in a UEFI variable that turns suspects of
 *  the slow or missing USB keyboard off at run time, so a board test needs
 *  no rebuild.  Only DEBUG builds read it (DEBUG_CODE on); RELEASE ignores
 *  it.
 *
 *    Name  UsbDebug
 *    GUID  gRK3588DxeFormSetGuid {10f41c33-a468-42cd-85ee-7043213f73a3}
 *    Type  UINT32, attributes NV+BS+RT (so Windows can set it too)
 *
 *  OnScreenKeyboardDxe (edk2-extras), XhciDxe (edk2-ui-patches 0025) and
 *  EhciDxe (edk2-ui-patches 0027, 0028)
 *  read the same variable with their own copy of the name and the GUID.
 *  An absent or wrongly sized variable is 0: everything as built.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef __RK3588_USB_DEBUG_H__
#define __RK3588_USB_DEBUG_H__

#include <Library/UefiRuntimeServicesTableLib.h>

#define USB_DEBUG_VARIABLE  L"UsbDebug"

#define USB_DEBUG_NO_USBC_POLL   BIT0  // UsbcDp: no 200 ms USB-C timer after EndOfDxe
#define USB_DEBUG_NO_OSK         BIT1  // OnScreenKeyboardDxe: gone at EndOfDxe
#define USB_DEBUG_NO_SS_EP0_FIX  BIT2  // XhciDxe: stock EP0 path (bcdUSB, Evaluate Context)
#define USB_DEBUG_NO_LATENCY     BIT3  // RK3588Dxe: no TPL latency monitor timers
#define USB_DEBUG_EHCI_PHASE0    BIT4  // EhciDxe: stock periodic placement (all interrupt QHs in frame 0)
#define USB_DEBUG_EHCI_NO_TRACE  BIT5  // EhciDxe: no per-completion trace of split interrupt transfers

STATIC
inline
UINT32
UsbDebugMask (
  VOID
  )
{
  UINT32  Mask;
  UINTN   Size;

  Mask = 0;
  Size = sizeof (Mask);
  if (EFI_ERROR (gRT->GetVariable (USB_DEBUG_VARIABLE, &gRK3588DxeFormSetGuid, NULL, &Size, &Mask)) ||
      (Size != sizeof (Mask)))
  {
    return 0;
  }

  return Mask;
}

#endif // __RK3588_USB_DEBUG_H__
