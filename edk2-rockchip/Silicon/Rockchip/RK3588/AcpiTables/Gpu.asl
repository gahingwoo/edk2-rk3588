/** @file
 *
 *  Mali-G610 (Valhall CSF) GPU.
 *
 *  From the gpu@fb000000 node of mainline
 *  arch/arm64/boot/dts/rockchip/rk3588-base.dtsi:
 *    reg = <0x0 0xfb000000 0x0 0x200000>
 *    interrupts = GIC_SPI 92, 93, 94 (IRQ_TYPE_LEVEL_HIGH)
 *    interrupt-names = "job", "mmu", "gpu"
 *    compatible = "rockchip,rk3588-mali", "arm,mali-valhall-csf"
 *  GSIV = SPI + 32. No dma-coherent property, so _CCA is 0.
 *
 *  PD_GPU and the GPU clocks are left on by RK3588Dxe when
 *  PcdGpuPowerOnAtBoot is set; this device has no power methods.
 *  The core clock is SCMI clock 5 (SCMI_CLK_GPU), see Scmi.asl.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include "AcpiTables.h"

Device (GPU0) {
  Name (_HID, "RKCP7410")
  Name (_UID, 0)
  Name (_CCA, 0)
  Name (_STA, 0xF)

  //
  // The backlight of a MIPI DSI panel, for the display driver
  // (wddm-mali maliwddm, backlight.c), as on the RK3576 boards.
  //
  // BLPR is 0 here; AcpiPlatformDxe sets it to 1, and BLPA to the physical
  // address of the PWM channel's registers (PERIOD_HPR, DUTY_LPR, CTRL at
  // 0x4, 0x8, 0xC of the channel's 16 bytes), when the screen the OS gets is
  // a DSI panel whose backlight the firmware lit
  // (ROCKCHIP_DSI_PANEL_PROTOCOL BacklightPwm).  Only then does _CRS carry
  // the channel as a second memory resource after the GPU's: the driver
  // takes it as "this screen is an internal panel, and here is its
  // backlight", and the absence of one as HDMI.  The firmware leaves the
  // channel running in continuous mode; the driver changes only DUTY, under
  // the channel's LOCK bit.  Both must stay plain Names: the patch finds
  // "Name (BLPR, 0)" and the DWORD of "Name (BLPA, ...)" by their NameOps
  // (BLPA's default is not 0, so that it is encoded as a DWORD).
  //
  Name (BLPR, 0)
  Name (BLPA, 0xFEBF0030)

  Method (_CRS, 0x0, Serialized) {
    Name (RBUF, ResourceTemplate () {
      Memory32Fixed (ReadWrite, 0xfb000000, 0x200000)
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 124 }  // job
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 125 }  // mmu
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 126 }  // gpu
    })
    If (BLPR) {
      Name (BBUF, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFEBF0030, 0x10, BLMR)                  // backlight PWM channel
      })
      CreateDWordField (BBUF, BLMR._BAS, BLBA)
      Store (BLPA, BLBA)
      ConcatenateResTemplate (RBUF, BBUF, Local0)
      Return (Local0)
    }
    Return (RBUF)
  }

  Name (_DSD, Package () {
    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
    Package () {
      Package () { "interrupt-names", Package () { "job", "mmu", "gpu" } },
    }
  })
}
