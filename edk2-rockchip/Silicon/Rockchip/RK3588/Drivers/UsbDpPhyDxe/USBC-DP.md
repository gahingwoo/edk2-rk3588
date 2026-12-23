# USB-C DisplayPort on RK3588 (firmware)

A DisplayPort monitor, USB-C to DP cable, adapter or dock on a board's USB-C
port, in UEFI and for the OS. Boards opt in with a `UsbcPortLib` (FUSB302
bus, VBUS switch, SBU bias pins) and `PcdUsbcDpSupported`; the TaishanPi 4M
is the first. Setup: USB/DP Combo PHY, **USB-C DisplayPort** (on by default
on the 4M). Off: the PHY gets the fixed `PcdDp0LaneMux` as before.

Board-tested on the TaishanPi 4M: the alt mode handed to Windows (2026-12-20)
and hot-plug there (2026-12-21), with
[wddm-mali](https://github.com/gahingwoo/wddm-mali/blob/main/docs/USBC-DP.md).
A picture from the firmware itself over USB-C has no recorded run.

## What happens

| When | What |
|---|---|
| Boot (UsbDpPhyDxe entry) | FUSB302 measures CC. A sink: VBUS on, PD 2.0 contract (5 V source, DFP), Discover Identity/SVIDs/Modes, Enter Mode, DP Status, DP Configure. Pin D if offered (2 DP lanes + USB3), else C or E (4 lanes, no USB3). PHY lanes, AUX polarity and SBU bias follow the orientation. HPD into DP0 from the GRF: the partner's HPD, else forced low. |
| GOP (EndOfDxe) | DP0 is a normal connector. Detect needs HPD and an AUX answer; the EDID modes are capped to what the link carries. Connector Priority and Duplicate Output decide as for any connector (default order HDMI0, HDMI1, DP0). |
| While UEFI runs | 200 ms poll. Plug-in: negotiated as at boot, PHY re-mapped, DP0 lit with the current GOP mode (`gRockchipDisplayHotplugEventGuid`). Partner HPD changes go to the GRF. Unplug: HPD low. |
| ExitBootServices | Alt mode entered: FUSB302 left running (no reset), DP powered in the PHY, HPD forced high. Otherwise GRF HPD bits back to 00, an idle FUSB302 reset to power-on state, VBUS off. |

Nothing plugged in: the same PHY mapping and HPD as before (plus a ~30 ms CC
probe). A USB disk: no PD answer, about 1 s of caps at boot, no VBUS cycle.
A failed step leaves the port plain USB; every wait has a timeout.

## Serial log

```
TSPI-4M USB-C TypeC: FUSB302 id 0x.., CC1 Rd, CC2 open
TSPI-4M USB-C TypeC: partner sink (Rd), orientation normal (CC1); FUSB302 left with Rp on CC1
TSPI-4M USB-C DP alt mode: configured; caps sent 1 acked 1, VCONN off, VBUS cycled 0; id 0x.. mode 0x.. status 0x.. config 0x..; pin D (2 lanes), HPD high
UsbcDp: boot: port DisplayPort, normal, 2 DP lanes on pads 2/3, USB3 on; PMA 0x288 0x.., 0x38C 0x.., VO0 GRF 0x0c40
DP over USB-C: DPCD rev 0x.., 2 lanes at 5400000 kb/s per lane, modes up to 360000 kHz
DetectDisplays: DP0 status: Success
UsbcDp: something on CC1, probing          (hot-plug)
UsbcDp: DisplayPort monitor plugged in, asking the GOP to look at DP0
LcdGraphicsOutputHotplug: DP0 lit with the current 1920x1080 mode: Success
UsbcDp: ExitBootServices, alt mode kept for the OS: port DisplayPort, ...
```

With pin C/E (4 lanes, no USB3) the PHY stays in reset until DP is powered,
and the boot line says `PMA in reset until DP powers on` instead of the PMA
values: a PMA access in that state stalls the bus. The PHY code checks the
CRU reset bit before every such access. `UsbcDp NNNN ms:` lines mark each
PHY step.

With 4 lanes the USB 2 side of the port stays. The USB3 port is disabled in
USB_GRF_USB3OTG0_CON1 but still counted (0x1189, where mainline writes
0x0188), because Windows refuses an xHC whose USB 3 protocol capability names
a port that does not exist (live dump 0x144, 0x1029). When Windows boots with
USB3 off, AcpiPlatformDxe checks the xHC's registers and hides `XHC0` if they
do not agree. Expected:

```
AcpiPlatform: XHC0: MaxPorts 2, USB 2 protocol: first port 1, count 1
AcpiPlatform: XHC0: MaxPorts 2, USB 3 protocol: first port 2, count 1
AcpiPlatform: XHC0: USB 3 port off (CON1 0x1189), USB 2 left to the OS
```

`VO0 GRF` bits 11:10 = 11 HPD forced high, 01 forced low; bits 7:0 lane
select; bits 9:8 AUX polarity (11 flipped).

## Contract with an OS display driver

The same as RK3576 (edk2-rk3576 `docs/usbc-dp.md`, wddm-mali
`docs/USBC-DP.md`): only hardware state is passed, no ACPI device, variable
or PCD. Also when HDMI is the boot screen and the DP sink is only there for
the OS: the alt mode is still entered at boot and kept at ExitBootServices.

| Firmware leaves (alt mode entered) | RK3588 | RK3576 |
|---|---|---|
| HPD forced high | VO0_GRF_CON0 (0xFD5A6000) bits 11:10 = 11 | VO1_GRF_SOC_CON0 bits 11:10 |
| Lane select, AUX polarity | VO0_GRF_CON0 bits 7:0, 9:8 | VO1_GRF_SOC_CON0 |
| DP lane enables, DP mux | PHY0 PMA 0xFED88288 bits 3:0, 7:4 | PMA 0x288 |
| DP_INIT_RSTN | PMA 0xFED8838C bit 3 | same |
| Lanes | 2 (pin D) or **4** (C, E) | always 2 |
| Controller | DP0 0xFDE50000 (DW DP, `rockchip,rk3588-dp`), PD_VO0, quad pixel mode | DP0 0x27E40000, PD_VO1, dual pixel |
| CRTC | UEFI drives every output from **VP2** (V0PLL); with "Four Displays (experimental)" DP0 is on VP1 (`Drivers/Vop2Dxe/FOUR-DISPLAYS.md`). DP the GOP screen: VP2 to DP0. HDMI boot: VP2 to HDMI0, DP0 unclaimed | DP on VP1 (VPLL) |

Without the alt mode the GRF HPD bits are 00 at ExitBootServices, so `11`
alone says "a DP partner took the configuration".

## What wddm-mali would change for RK3588

There is no RK3588 display KMD yet (G610 work is at the scoping stage);
for the `usbc-dp` design to carry over:

- Addresses and bits from the table above; PD_VO0 instead of PD_VO1.
- Lane count from PMA 0x288 bits 3:0 (2 or 4) and pads from the GRF lane
  select; train 4 lanes for pins C/E.
- A second display on a VP other than VP2 (VP0 or VP1) with a PLL other
  than V0PLL (GPLL/CPLL/AUPLL divider), DP0 muxed to it (RK3588_DP0_MUX in
  DSP_IF_EN); VP2 stays HDMI's. When DP is the boot screen it is already on
  VP2.
- Quad pixel mode TU/threshold values, and the RK3588 drive tables
  (`rk3588_dp_tx_drv_ctrl_*` in phy-rockchip-usbdp.c).

## Limits

- Under Windows, hot-plug needs woa-rockchip's `rkusbcpd` (TaishanPi 4M:
  ACPI `\_SB.I2C1.PDC0`, `RKCP0302`, present only with the option on). It
  adopts the PD session left here with Soft_Reset. Without it a cable or a
  USB device plugged in after ExitBootServices gets nothing, not even 5 V:
  VBUS is off on an idle port. Plug it in before power-on, or set "USB-C
  DisplayPort" to Disabled, which leaves VBUS on all the time.
- No GOP at boot (nothing detected and Force Output off): a hot-plugged
  monitor is not lit.
- Hot-plug lights DP0 with the GOP's current mode; a mode the link cannot
  carry (e.g. 4K60 on 2 lanes) is skipped with a log line.
- A partner that sends PD requests after boot under Windows gets no answer
  and may drop the mode.

## Code

| File | What |
|---|---|
| `Silicon/Rockchip/Library/Fusb302Lib/` | FUSB302 probe, watch, PD and alt mode (from RK3576 `Rk3576Fusb302Lib`) |
| `.../Fusb302Lib/HostTest/` | `make run`: PD messages, pin/lane choice, lane mapping |
| `UsbcDp.c` | boot, hot-plug timer, ExitBootServices |
| `UsbDpTypecMap.h` | orientation and lanes to PHY mux, GRF lane select, SBU |
| `UsbDpPhyDxe.c` | `UsbDpPhyTypecSetup/Apply`, `UsbDpPhySetHpd`, `UsbDpPhyDpPowerOn` |
| `DwDpLib.c` | USB-C detect (HPD wait, AUX required, mode cap) |
| `LcdGraphicsOutputDxe.c` | `LcdGraphicsOutputHotplug` |
| `Platform/LCKFB/TaishanPi4M/Library/UsbcPortLib/` | 4M pins |
