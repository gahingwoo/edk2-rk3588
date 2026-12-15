/** @file
 *
 *  i2s5_8ch, the audio interface that feeds HDMI0.
 *
 *  Driver: worproject rk3xi2sbus (ACPI\RKCP3003) + csaudiork3x.  The bus
 *  driver reads "rockchip,dma", "rockchip,tx", "rockchip,rx" and
 *  "rockchip,tplg" from the _DSD below; "rockchip,tplg" = "hdmi" makes
 *  csaudiork3x publish one HDMI render endpoint ("Rockchip HDMI") and no
 *  capture.  The I2S runs as clock master with I2S_CLKDIV TXM = 4 and
 *  TSD = 64, so MCLK 12.288 MHz gives 48 kHz.
 *
 *  Same _HID as the other I2S-TDM devices (I2S0, the ES8388); a distinct
 *  _UID (5, the block's number) keeps the instances apart.
 *
 *  From mainline rk3588-base.dtsi:
 *
 *    i2s5_8ch: i2s@fddf0000 {
 *      reg = <0x0 0xfddf0000 0x0 0x1000>;
 *      interrupts = <GIC_SPI 185 IRQ_TYPE_LEVEL_HIGH 0>;   GSIV 217
 *      clocks = MCLK_I2S5_8CH_TX (tx and rx), HCLK_I2S5_8CH;
 *      dmas = <&dmac2 2>;  dma-names = "tx";               TX only
 *      power-domains = <&power RK3588_PD_VO1>;
 *    };
 *
 *  Nothing in ACPI sets the clocks.  The firmware does, at ExitBootServices
 *  (DwHdmiQpAudio.c, PcdHdmiAudioPreset), only when GOP brought HDMI0 up as
 *  an HDMI link to a sink with basic audio: mclk_i2s5_8ch_tx = 12.288 MHz,
 *  the i2s5 clocks ungated, and HDMI0 set up for 48 kHz 2-channel L-PCM.
 *
 *  _STA reports the device only if that ran: CRU_CLKSEL_CON142[1:0] = 1
 *  (clk_i2s5_8ch_tx = the fraction; reset value 0, and nothing else in the
 *  firmware writes it), the i2s5 gates open (GATE_CON62 bits 6, 7, 8, 12
 *  clear), and PD_VO1 on (PMU1 repair status bit 18).  hclk_i2s5 hangs off
 *  hclk_vo1: touching I2S5 with the domain off aborts.
 *
 *  "rockchip,rx" is 2 because the bus driver expects the key; the block has
 *  no receiver and the HDMI topology installs no capture endpoint, so it is
 *  never used.
 *
 *  NOT RUN WITH ANY OPERATING SYSTEM.  It compiles.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include "AcpiTables.h"

Device (I2S5) {
  Name (_HID, "RKCP3003")
  Name (_UID, 5)
  Name (_CCA, 0)

  Method (_STA, 0, Serialized) {
    OperationRegion (PMUS, SystemMemory, 0xFD8D8290, 0x4)
    Field (PMUS, DWordAcc, NoLock, Preserve) {
      RPST, 32
    }
    OperationRegion (CRUS, SystemMemory, 0xFD7C0538, 0x4)
    Field (CRUS, DWordAcc, NoLock, Preserve) {
      C142, 32
    }
    OperationRegion (CRUG, SystemMemory, 0xFD7C08F8, 0x4)
    Field (CRUG, DWordAcc, NoLock, Preserve) {
      G62, 32
    }

    If ((RPST & 0x40000) == 0) {
      Return (0x0)
    }
    If ((C142 & 0x3) != 0x1) {
      Return (0x0)
    }
    If ((G62 & 0x11C0) != 0) {
      Return (0x0)
    }
    Return (0xF)
  }

  Method (_CRS, 0x0, Serialized) {
    Name (RBUF, ResourceTemplate () {
      Memory32Fixed (ReadWrite, 0xFDDF0000, 0x1000)
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 217 }
    })
    Return (RBUF)
  }

  Name (_DSD, Package () {
    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
    Package () {
      Package (2) { "rockchip,dma", "DMA2" },
      Package (2) { "rockchip,tx", 2 },
      Package (2) { "rockchip,rx", 2 },
      Package (2) { "rockchip,tplg", "hdmi" },
    }
  })

  Name (_DEP, Package () { \_SB.DMA2 })
}
