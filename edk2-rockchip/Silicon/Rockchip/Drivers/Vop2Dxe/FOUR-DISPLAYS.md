# Four displays on RK3588 (firmware)

Setup: `Rockchip Platform Configuration`, `Display`, **Four Displays
(experimental)**. Off by default; a board opts in with
`PcdDisplayFourPortsSupported` (TaishanPi 4M). Not tested on a board.

The firmware normally drives every output from VP2, one display at a time.
With the option on each output has a video port of its own, so that a Windows
driver can run all four together. The firmware still shows one display.

| Output | Port | Window | Pixel clock |
|---|---|---|---|
| HDMI0 | VP0 | Esmart0 | HDMI0 PHY |
| DP0 (USB-C) | VP1 | Esmart1 | V0PLL (dclk_vop1_src) |
| HDMI1 | VP2 | Esmart3 | HDMI1 PHY |
| DSI0 or DSI1 | VP3 | Esmart2 | V0PLL |

The table is `Include/Library/DisplayPortMap.h`; `tests/display-port-map-host`
checks the register values. Change it there and nowhere else, with a new layout
number.

## Contract with the driver

`\_SB.GPU0.DSP4` (integer) is the layout: 0 or no object, everything is on VP2;
1, the table above. It is 1 only when the option is on, the VOP2 really has the
arrangement and PD_VOP, PD_VO0 and PD_VO1 are on.

| With DSP4 = 1 | Value |
|---|---|
| OVL_LAYER_SEL, OVL_PORT_SEL | 0x46571302, 0xB4B47531 |
| HDR0_SRC_COLOR_CTRL | 0 |
| ACLK_VOP | at least 500 MHz |
| Clock gates and resets | open, for both HDMI ports, DP0 and both DSI hosts (`DPM_GATES`, `DPM_RESETS`) |
| HDMI pins, HPD path, DDC | both ports, with or without the option |

Left to the driver: the timing, window and PHY of every output the firmware did
not light, the INIT, CMN and LANE resets of the HDMI PHYs, HDMI sound on those
outputs, the AXI bus of the windows (Esmart2 and 3 on AXI1) and the USB-C alt
mode of a monitor plugged in later.

The driver's setting `Displays4` and this option go together. A driver without
it finds the picture on an unexpected port and leaves the display alone.

## Same picture on several monitors

`Duplicate Primary Display` works as before, now with a port per monitor. A
panel's timing is not sent to a monitor any more, nor a monitor's to the panel.
