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

  Method (_CRS, 0x0, Serialized) {
    Name (RBUF, ResourceTemplate () {
      Memory32Fixed (ReadWrite, 0xfb000000, 0x200000)
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 124 }  // job
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 125 }  // mmu
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 126 }  // gpu
    })
    Return (RBUF)
  }

  Name (_DSD, Package () {
    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
    Package () {
      Package () { "interrupt-names", Package () { "job", "mmu", "gpu" } },
    }
  })
}
