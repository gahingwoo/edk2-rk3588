# USB disk mode on RK3588 (firmware)

USB disk mode shows the eMMC, an NVMe drive or an SD card to
a PC as an ordinary USB disk, read only or writable. The menu, the SCSI layer
and the USB device driver are `UsbDiskModeDxe` in
[edk2-extras](https://github.com/gahingwoo/edk2-extras); this directory has the
port. The TaishanPi 4M is the first board: its USB-C port, USB 3 or USB 2.
Only in a build with `build.sh --extras --usb-disk`, and in no release yet. The
USB ID is 1d6b:0104 with our own strings until there is one of our own
(`Rockchip.dsc.inc`). Only boards with a `UsbcPortLib` get the menu.

Three ways to it: the last entry of the list of systems, F3 there or under the
logo, and Device Manager > USB Disk Mode. The first two open the same pages
and come back when these are left (`PlatformBootManagerLib/UsbDiskAuto.c`).
A request on the boot disk starts it as well (edk2-extras
`docs/USB-DISK-AUTO.md`).

The board has a supply of its own (12 V): the cable to the PC neither powers
it nor gets power from it. The mode turns the firmware's 5 minute watchdog
off; the SoC's watchdog runs only under an OS.

Tested on the TaishanPi 4M over USB 3 (2026-12-23): eMMC read 151 MB/s and
write 99 MB/s, NVMe read 265 MB/s, SD card written with no data lost. That was
with edk2-extras cb191bd, from the menu. The order of the steps below and what
happens when one fails: `tests/run.sh usb-device-port`.

## Beside DisplayPort Alt Mode

Until the mode is started from the menu nothing changes: `UsbcDp.c` polls the
FUSB302, negotiates DisplayPort and hands the port to the OS as `USBC-DP.md`
says.

When it is started, in this order:

| Step | What |
|---|---|
| Settings saved | `RkFvbDxe` writes the variables out, then nothing until the reset. TF-A's write at a reset is armed at ExitBootServices only, which the mode never reaches. |
| `UsbcDpRelease` | Refused while DisplayPort runs on the port: it may be the screen in use. Else the 200 ms poll ends, HPD low, AUX bias off. |
| xHCI let go | DRD0's PCI I/O is opened exclusively, so `XhciDxe` stops and cannot come back. The other USB ports go on. |
| VBUS off, Rd shown | The PC supplies VBUS from here on. |
| PC plugged in | USBDP PHY 0 from its reset, lanes by orientation, then the DWC3 core. A PLL that does not lock leaves USB 2. |

The mode ends with a restart, so the port, the PHY and the xHC's port count
(`XHC0` for Windows) come back as after any boot.

With the "USB-C DisplayPort" option off it works the same way; the poll was
never started then.

## Serial log

```
FvbHandoverRelease: variables saved, no more writes to the boot disk until the reset
UsbcDp: port given up (idle), no more hot-plug until the reset
UsbDiskMode: plugged in, orientation 1
UsbDevicePort: DRD0 for device mode, orientation 1, USB3 PHY up, u2phy0 status 0x........
Dwc3Device: running, core 0x5533...., up to SuperSpeed, receive burst .., ...
```
