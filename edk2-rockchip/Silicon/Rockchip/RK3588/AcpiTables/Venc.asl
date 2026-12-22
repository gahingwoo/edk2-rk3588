/** @file
 *
 *  Secondary System Description Table (SSDT): one RK3588 video encoder
 *  core (rkvenc0, VEPU580) for the Windows test driver in woa-rockchip
 *  (drivers/video/rkvenc).
 *
 *  Installed only when "Video encoder (experimental)" is enabled in setup
 *  (PcdAcpiVenc) on a board that sets PcdAcpiVencSupported:
 *  AcpiPlatformDxe skips any SSDT with OEM table ID "RKVENC" otherwise.
 *  RK3588Dxe powers PD_VENC0 and sets the core's clocks under the same
 *  condition (Venc.c); nothing here changes any of that.
 *
 *  From the RK3588 TRM and Rockchip's rk3588s.dtsi (mainline has no node):
 *
 *    rkvenc0: rkvenc-core@fdbd0000 {
 *      reg = <0x0 0xfdbd0000 0x0 0x6000>;
 *      interrupts = <GIC_SPI 101 IRQ_TYPE_LEVEL_HIGH>;       GSIV 133
 *      power-domains = <&power RK3588_PD_VENC0>;
 *    };
 *    rkvenc0_mmu: iommu@fdbdf000 {
 *      reg = <0x0 0xfdbdf000 0x0 0x40>, <0x0 0xfdbdf040 0x0 0x40>;
 *      interrupts = <GIC_SPI 99 ...>, <GIC_SPI 100 ...>;     GSIV 131, 132
 *    };
 *
 *  Resources, in the order the driver reads them:
 *    memory 0     0xFDBD0000, 64 KiB: the core, and at +0xF000 and +0xF040
 *                 its two IOMMU instances
 *    interrupt 0  133, the core
 *    interrupt 1  131, IOMMU instance 0
 *    interrupt 2  132, IOMMU instance 1
 *
 *  _STA reports the device only while PD_VCODEC is on (PMU_PWR_STATUS bit 2
 *  clear), PD_VENC0 is on (PMU_REPAIR_STATUS bit 5) and the core's clocks
 *  are ungated (CLKGATE_CON47 bits 0-6). A register access to a powered
 *  down domain is an SError; this keeps a driver from being started
 *  against one.
 *
 *  CRST (0) resets the core as \_SB.VDEC.CRST resets a decoder: bus idle
 *  request on PD_VENC0 (PMU_REQ bit 4), SOFTRST_CON47 bits 2-6 (H/A_RKVENC0
 *  and their BIUs, RKVENC0_CORE; rst-rk3588.c) asserted for 10 us and
 *  released, idle request released. Its IOMMU is reset with it: the driver
 *  programs it again. Returns 0, 1 for an argument other than 0, 2 when the
 *  bus did not go idle (nothing was reset).
 *
 *  _CCA 0: the encoder is not cache coherent.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("Venc.aml", "SSDT", 2, "RKCP  ", "RKVENC  ", 1)
{
  Scope (\_SB) {
    Device (VENC) {
      Name (_HID, "RKCP0580")
      Name (_UID, 0)
      Name (_CCA, 0)

      // PMU_REQ, ACK, IDLE (0xFD8D8000 + 0x10C, 0x118, 0x120)
      OperationRegion (PMUI, SystemMemory, 0xFD8D810C, 0x18)
      Field (PMUI, DWordAcc, NoLock, WriteAsZeros) {
        PREQ, 32,
        Offset (0x0C),
        PACK, 32,
        Offset (0x14),
        PIDL, 32
      }
      // PMU_PWR_STATUS.  Read only.
      OperationRegion (PMUS, SystemMemory, 0xFD8D8180, 0x4)
      Field (PMUS, DWordAcc, NoLock, Preserve) {
        PSTA, 32
      }
      // PMU_REPAIR_STATUS.  Read only.
      OperationRegion (PMUR, SystemMemory, 0xFD8D8290, 0x4)
      Field (PMUR, DWordAcc, NoLock, Preserve) {
        PREP, 32
      }
      // CRU_CLKGATE_CON47 (0xFD7C0000 + 0x800 + 47 * 4).  Read only.
      OperationRegion (CRUG, SystemMemory, 0xFD7C08BC, 0x4)
      Field (CRUG, DWordAcc, NoLock, Preserve) {
        GT47, 32
      }
      // CRU_SOFTRST_CON47 (0xFD7C0000 + 0xA00 + 47 * 4).  Masked writes.
      OperationRegion (CRUR, SystemMemory, 0xFD7C0ABC, 0x4)
      Field (CRUR, DWordAcc, NoLock, WriteAsZeros) {
        SR47, 32
      }

      // Wait until (PACK & Arg0) and (PIDL & Arg0) both equal Arg1.
      Method (WIDL, 2, Serialized) {
        Local0 = 0
        While (Local0 < 1000) {
          If (((PACK & Arg0) == Arg1) && ((PIDL & Arg0) == Arg1)) {
            Return (1)
          }
          Stall (10)
          Local0++
        }
        Return (0)
      }

      Method (CRST, 1, Serialized) {
        If (Arg0 != 0) {
          Return (1)
        }
        PREQ = 0x00100010        // PD_VENC0 idle request, bit 4
        If (WIDL (0x10, 0x10) == 0) {
          PREQ = 0x00100000
          Return (2)
        }
        SR47 = 0x007C007C        // SOFTRST_CON47 bits 2-6
        Stall (10)
        SR47 = 0x007C0000
        PREQ = 0x00100000
        WIDL (0x10, 0)
        Return (0)
      }

      Method (_STA, 0, Serialized) {
        If (((PSTA & 0x4) != 0) || ((PREP & 0x20) == 0) || ((GT47 & 0x7F) != 0)) {
          Return (0x0)
        }
        Return (0xF)
      }

      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFDBD0000, 0x10000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 133 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 131 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 132 }
      })
    }
  }
}
