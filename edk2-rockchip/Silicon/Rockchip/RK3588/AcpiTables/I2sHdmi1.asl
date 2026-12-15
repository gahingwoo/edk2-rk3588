/** @file
 *
 *  i2s6_8ch, the audio interface that feeds HDMI1.
 *
 *  The HDMI1 twin of I2sHdmi0.asl (\_SB.I2S5, i2s5_8ch, HDMI0); the same
 *  driver and _DSD keys, other registers.
 *
 *  Driver: worproject rk3xi2sbus (ACPI\RKCP3003) + csaudiork3x, "hdmi"
 *  topology: one HDMI render endpoint, no capture.  The I2S runs as clock
 *  master with I2S_CLKDIV TXM = 4 and TSD = 64, so MCLK 12.288 MHz gives
 *  48 kHz.
 *
 *  Same _HID as the other I2S-TDM devices; _UID 6, the block's number,
 *  keeps it apart from I2S0 and I2S5.
 *
 *  From mainline rk3588-extra.dtsi:
 *
 *    i2s6_8ch: i2s@fddf4000 {
 *      reg = <0x0 0xfddf4000 0x0 0x1000>;
 *      interrupts = <GIC_SPI 186 IRQ_TYPE_LEVEL_HIGH 0>;   GSIV 218
 *      clocks = MCLK_I2S6_8CH_TX (tx and rx), HCLK_I2S6_8CH;
 *      dmas = <&dmac2 4>;  dma-names = "tx";               TX only
 *      power-domains = <&power RK3588_PD_VO1>;
 *    };
 *
 *  Nothing in ACPI sets the clocks.  The firmware does, at ExitBootServices
 *  (DwHdmiQpAudio.c, PcdHdmiAudioPreset), only when GOP brought HDMI1 up as
 *  an HDMI link to a sink with basic audio: mclk_i2s6_8ch_tx = 12.288 MHz,
 *  the i2s6 clocks ungated, and HDMI1 set up for 48 kHz 2-channel L-PCM.
 *
 *  _STA reports the device only if that ran (clk-rk3588.c):
 *  CRU_CLKSEL_CON146[1:0] = 1 (clk_i2s6_8ch_tx = the fraction; reset value
 *  0, and nothing else in the firmware writes it), the i2s6 tx gates open
 *  (GATE_CON62 bits 13, 14, 15 clear), hclk_i2s6_8ch open (GATE_CON63
 *  bit 3 clear), and PD_VO1 on (PMU1 repair status bit 18).  hclk_i2s6
 *  hangs off hclk_vo1: touching I2S6 with the domain off aborts.
 *
 *  "rockchip,rx" is 4, the tx channel, because the bus driver expects the
 *  key; the HDMI topology installs no capture endpoint, so it is never
 *  used.
 *
 *  NOT RUN WITH ANY OPERATING SYSTEM.  It compiles.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include "AcpiTables.h"

Device (I2S6) {
  Name (_HID, "RKCP3003")
  Name (_UID, 6)
  Name (_CCA, 0)

  Method (_STA, 0, Serialized) {
    OperationRegion (PMUS, SystemMemory, 0xFD8D8290, 0x4)
    Field (PMUS, DWordAcc, NoLock, Preserve) {
      RPST, 32
    }
    OperationRegion (CRUS, SystemMemory, 0xFD7C0548, 0x4)
    Field (CRUS, DWordAcc, NoLock, Preserve) {
      C146, 32
    }
    OperationRegion (CRUG, SystemMemory, 0xFD7C08F8, 0x8)
    Field (CRUG, DWordAcc, NoLock, Preserve) {
      G62, 32,
      G63, 32
    }

    If ((RPST & 0x40000) == 0) {
      Return (0x0)
    }
    If ((C146 & 0x3) != 0x1) {
      Return (0x0)
    }
    If ((G62 & 0xE000) != 0) {
      Return (0x0)
    }
    If ((G63 & 0x8) != 0) {
      Return (0x0)
    }
    Return (0xF)
  }

  Method (_CRS, 0x0, Serialized) {
    Name (RBUF, ResourceTemplate () {
      Memory32Fixed (ReadWrite, 0xFDDF4000, 0x1000)
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 218 }
    })
    Return (RBUF)
  }

  Name (_DSD, Package () {
    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
    Package () {
      Package (2) { "rockchip,dma", "DMA2" },
      Package (2) { "rockchip,tx", 4 },
      Package (2) { "rockchip,rx", 4 },
      Package (2) { "rockchip,tplg", "hdmi" },
    }
  })

  Name (_DEP, Package () { \_SB.DMA2 })
}
