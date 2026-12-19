/** @file
 *
 *  HDMI receiver (Synopsys DesignWare HDMI RX controller with its own PHY
 *  and DMA writer), for woa-rockchip's rk3xhdmirx capture driver.
 *
 *  From mainline rk3588-extra.dtsi:
 *
 *    hdmi_receiver: hdmi_receiver@fdee0000 {
 *      compatible = "rockchip,rk3588-hdmirx-ctrler", "snps,dw-hdmi-rx";
 *      reg = <0x0 0xfdee0000 0x0 0x6000>;
 *      interrupts = <GIC_SPI 177 ...>,      cec   GSIV 209
 *                   <GIC_SPI 178 ...>,      hdmi  GSIV 210
 *                   <GIC_SPI 179 ...>;      dma   GSIV 211
 *      power-domains = <&power RK3588_PD_VO1>;
 *      rockchip,grf = <&sys_grf>; rockchip,vo1-grf = <&vo1_grf>;
 *    };
 *
 *  Resource order is fixed and the driver relies on it: memory, then the
 *  interrupts hdmi, dma, cec, then the 5V detect GPIO interrupt.
 *
 *  The firmware sets the pins (board library) and opens the clocks and
 *  resets at ReadyToBoot (RK3588Dxe HdmiRx.c, PcdHdmiRxSupported).  SYS_GRF
 *  and VO1_GRF are shared with other blocks, so they are not in _CRS: the
 *  driver maps the few registers it needs by address.
 *
 *  _STA reports the device only with PD_VO1 on (PMU1 repair status bit 18)
 *  and pclk_hdmirx open (CRU GATE_CON61 bit 10 clear): an access with
 *  either off aborts.
 *
 *  The board defines, before including this file:
 *    BOARD_HDMIRX_DET_GPIO   "\\_SB.GPIx" of the 5V detect pin
 *    BOARD_HDMIRX_DET_PIN    its pin number (GPIO_PIN_xx)
 *    BOARD_HDMIRX_HPD_LEVEL  1: the controller's HPD output is active high
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include "AcpiTables.h"

Device (HDRX) {
  Name (_HID, "RKCPDEE0")
  Name (_UID, 0)
  Name (_CCA, 0)

  Method (_STA, 0, Serialized) {
    OperationRegion (PMUS, SystemMemory, 0xFD8D8290, 0x4)
    Field (PMUS, DWordAcc, NoLock, Preserve) {
      RPST, 32
    }
    OperationRegion (CRUG, SystemMemory, 0xFD7C08F4, 0x4)
    Field (CRUG, DWordAcc, NoLock, Preserve) {
      G61, 32
    }

    If ((RPST & 0x40000) == 0) {
      Return (0x0)
    }
    If ((G61 & 0x400) != 0) {
      Return (0x0)
    }
    Return (0xF)
  }

  Method (_CRS, 0x0, Serialized) {
    Name (RBUF, ResourceTemplate () {
      Memory32Fixed (ReadWrite, 0xFDEE0000, 0x6000)
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 210 }
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 211 }
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 209 }
      GpioInt (Edge, ActiveBoth, Exclusive, PullUp, 0, BOARD_HDMIRX_DET_GPIO) { BOARD_HDMIRX_DET_PIN }
    })
    Return (RBUF)
  }

  Name (_DSD, Package () {
    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
    Package () {
      Package (2) { "hpd-trigger-level", BOARD_HDMIRX_HPD_LEVEL },
      // The 5V detect pin reads low with a source attached.
      Package (2) { "hdmirx-det-active-low", 1 },
    }
  })
}
