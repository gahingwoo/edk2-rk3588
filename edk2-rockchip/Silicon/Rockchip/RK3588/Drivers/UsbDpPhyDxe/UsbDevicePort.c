/** @file
 *
 *  The USB-C port behind USBDP PHY 0 as a USB device: the platform side of
 *  edk2-extras' USB disk mode (Protocol/UsbDevicePort.h).  USB-DISK-MODE.md
 *  says how it lives beside DisplayPort Alt Mode.
 *
 *  Nothing here runs until the mode is started from the menu.  Then:
 *
 *    Enter       XhciDxe is made to let go of DRD0 for good, UsbcDp.c gives
 *                the port up, VBUS goes off and the FUSB302 shows Rd, as a
 *                USB device does.
 *    GetState    A source on the CC lines or VBUS, and which way round.
 *    Connect     The PHY from its reset, for that orientation; the core reset
 *                with the settings it has as a host; "VBUS valid".  Device
 *                mode itself is ExtrasPkg's Dwc3Device.c.
 *    Disconnect  VBUS not valid, U3 port off, PHY in reset.
 *
 *  The mode ends with a reset of the board, which puts everything back.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/Fusb302Lib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/OtpLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UsbcPortLib.h>
#include <Protocol/NonDiscoverableDevice.h>
#include <Protocol/PciIo.h>
#include <Protocol/UsbDevicePort.h>
#include <Protocol/UsbDiskAuto.h>

#include "UsbcDp.h"

#define PHY_ID         0
#define DRD0_BASE      0xFC000000UL      // usb_host0_xhci, on USBDP PHY 0
#define U2PHY0_STATUS  0xFD5D00C0UL      // bit 6 bvalid, bit 7 avalid

STATIC CHAR8                    mSerial[17];
STATIC NON_DISCOVERABLE_DEVICE  *mController;
STATIC FUSB302_ORIENTATION      mOrientation;

/**
  The handle UsbHcd.c registered DRD0 on.
**/
STATIC
EFI_HANDLE
FindController (
  VOID
  )
{
  EFI_HANDLE               *Handles;
  EFI_HANDLE               Found;
  UINTN                    Count;
  UINTN                    Index;
  NON_DISCOVERABLE_DEVICE  *Device;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEdkiiNonDiscoverableDeviceProtocolGuid, NULL, &Count, &Handles))) {
    return NULL;
  }

  Found = NULL;
  for (Index = 0; Index < Count; Index++) {
    if (!EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEdkiiNonDiscoverableDeviceProtocolGuid, (VOID **)&Device)) &&
        (Device->Resources != NULL) && (Device->Resources->AddrRangeMin == DRD0_BASE) && (Device->Initialize != NULL))
    {
      Found       = Handles[Index];
      mController = Device;
      break;
    }
  }

  FreePool (Handles);
  return Found;
}

STATIC
EFI_STATUS
EFIAPI
PortEnter (
  IN EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This
  )
{
  EFI_STATUS           Status;
  EFI_HANDLE           Controller;
  EFI_PCI_IO_PROTOCOL  *PciIo;
  CONST USBC_PORT      *Port;

  Port       = UsbcPortGet (PHY_ID);
  Controller = FindController ();
  if ((Port == NULL) || (Controller == NULL)) {
    return EFI_NOT_FOUND;
  }

  //
  // First what can say no: a DisplayPort monitor on the port.
  //
  Status = UsbcDpRelease (PHY_ID);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Exclusive: DxeCore stops XhciDxe on this controller, with everything
  // plugged into it, and keeps every driver from starting on it again.
  //
  Status = gBS->OpenProtocol (
                  Controller,
                  &gEfiPciIoProtocolGuid,
                  (VOID **)&PciIo,
                  gImageHandle,
                  Controller,
                  EFI_OPEN_PROTOCOL_BY_DRIVER | EFI_OPEN_PROTOCOL_EXCLUSIVE
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "UsbDevicePort: the host stack keeps DRD0: %r\n", Status));
    return Status;
  }

  UsbDpPhySetVbusValid (PHY_ID, FALSE);

  //
  // With the "USB-C DisplayPort" option off nobody has set the pins up yet.
  //
  if (Port->Init != NULL) {
    Port->Init ();
  }

  Port->VbusSet (FALSE);
  if (!Fusb302SinkEnter (&Port->Fusb302)) {
    //
    // Rd is the chip's power-on state, so the port may well work; GetState
    // will say.
    //
    DEBUG ((DEBUG_ERROR, "UsbDevicePort: %a: could not set the FUSB302 up\n", Port->Fusb302.Name));
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
PortGetState (
  IN  EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This,
  OUT EXTRAS_USB_DEVICE_PORT_STATE     *State
  )
{
  FUSB302_ORIENTATION  Orientation;
  BOOLEAN              Attached;

  if (!Fusb302SinkState (&UsbcPortGet (PHY_ID)->Fusb302, &Attached, &Orientation)) {
    return EFI_DEVICE_ERROR;
  }

  if (Attached && (Orientation == Fusb302OrientationUnknown) && (mOrientation != Fusb302OrientationUnknown)) {
    //
    // VBUS and no Rp for a moment: the measurement fell into a message on
    // the CC line.  The plug has not turned round.
    //
    Orientation = mOrientation;
  }

  mOrientation       = Attached ? Orientation : Fusb302OrientationUnknown;
  State->Attached    = Attached;
  State->Orientation = (UINT8)mOrientation;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
PortConnect (
  IN     EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This,
  IN OUT BOOLEAN                          *SuperSpeed
  )
{
  EFI_STATUS     Status;
  UDP_TYPEC_MAP  Map;

  if (*SuperSpeed) {
    UdpTypecMap (mOrientation == Fusb302OrientationReverse, 2, &Map);
    *SuperSpeed = (BOOLEAN)!EFI_ERROR (UsbDpPhyDeviceModeOn (PHY_ID, &Map));
  }

  if (!*SuperSpeed) {
    UsbDpPhyDeviceModeOff (PHY_ID);
  }

  //
  // The core reset and its PHY settings, as for the host role
  // (UsbHcd.c InitializeXhciController); the xHC itself is not started.
  //
  Status = mController->Initialize (mController);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MicroSecondDelay (100 * 1000);         // the PHYs after the core's reset pulse
  UsbDpPhySetVbusValid (PHY_ID, TRUE);
  DEBUG ((
    DEBUG_INFO,
    "UsbDevicePort: DRD0 for device mode, orientation %u, USB3 PHY %a, u2phy0 status 0x%08x\n",
    mOrientation,
    *SuperSpeed ? "up" : "off",
    MmioRead32 (U2PHY0_STATUS)
    ));
  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
PortDisconnect (
  IN EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This
  )
{
  UsbDpPhySetVbusValid (PHY_ID, FALSE);
  UsbDpPhyDeviceModeOff (PHY_ID);
}

STATIC EXTRAS_USB_DEVICE_PORT_PROTOCOL  mPort = {
  EXTRAS_USB_DEVICE_PORT_REVISION,
  DRD0_BASE,
  TRUE,
  ExtrasUsbConnectorTypeC,
  NULL,
  mSerial,
  PortEnter,
  PortGetState,
  PortConnect,
  PortDisconnect
};

//
// For an installer: edk2-extras docs/USB-DISK-AUTO.md.
//
STATIC CONST EXTRAS_USB_DISK_REGION  mRegions[] = {
  { 34 * 512,    0x7FF * 512  },         // the place, idblock; then the Armbian request
  { 0x800 * 512, 0x4800 * 512 }          // FIT and the variable store
};
STATIC EXTRAS_USB_DISK_PLATFORM_PROTOCOL  mPlatform = {
  EXTRAS_USB_DISK_PLATFORM_REVISION,
  0,                                     // PcdUsbDiskBoardId
  NULL,
  ARRAY_SIZE (mRegions),
  mRegions,
  &gRockchipResetTypeMaskromGuid,
  NULL
};

VOID
UsbDevicePortInstall (
  VOID
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;
  UINT8       Id[16];
  UINT64      Hash;
  UINTN       Index;

  if (!FixedPcdGetBool (PcdUsbDiskMode) || (UsbcPortGet (PHY_ID) == NULL)) {
    return;
  }

  //
  // A serial number that is this board's own and stays the same, so that a
  // PC tells two boards apart: the FNV-1a hash of the SoC's ID.
  //
  OtpReadId (Id);
  Hash = 0xCBF29CE484222325ULL;
  for (Index = 0; Index < sizeof (Id); Index++) {
    Hash = MultU64x64 (Hash ^ Id[Index], 0x100000001B3ULL);
  }

  AsciiSPrint (mSerial, sizeof (mSerial), "%016lX", Hash);

  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (&Handle, &gExtrasUsbDevicePortProtocolGuid, &mPort, NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "UsbDevicePort: %r\n", Status));
    return;
  }

  if (FixedPcdGet32 (PcdUsbDiskBoardId) != 0x35880001) {
    return;                              // no ID, nothing for an installer
  }

  mPlatform.BoardId   = FixedPcdGet32 (PcdUsbDiskBoardId);
  mPlatform.BoardName = "TaishanPi 4M";
  gBS->InstallMultipleProtocolInterfaces (&Handle, &gExtrasUsbDiskPlatformProtocolGuid, &mPlatform, NULL);
}
