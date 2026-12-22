/** @file
 *
 *  Secondary System Description Table (SSDT): the RK3588 NPU (RKNN, three
 *  cores) for the Windows driver in woa-rockchip-npu.
 *
 *  Installed only when "NPU (experimental)" is enabled in setup (PcdAcpiNpu)
 *  on a board that sets PcdAcpiNpuSupported: AcpiPlatformDxe skips any SSDT
 *  with OEM table ID "RKNPU" otherwise.  RK3588Dxe sets the rail, powers the
 *  NPU domains and sets its clock under the same condition (Npu.c); nothing
 *  here changes any of that.
 *
 *  From mainline rk3588-base.dtsi:
 *
 *    rknn_core_0: npu@fdab0000 {
 *      reg = <0x0 0xfdab0000 0x0 0x1000>,     "pc"
 *            <0x0 0xfdab1000 0x0 0x1000>,     "cna"
 *            <0x0 0xfdab3000 0x0 0x1000>;     "core"
 *      interrupts = <GIC_SPI 110 IRQ_TYPE_LEVEL_HIGH 0>;     GSIV 142
 *      resets = <&cru SRST_A_RKNN0>, <&cru SRST_H_RKNN0>;
 *      power-domains = <&power RK3588_PD_NPUTOP>;
 *    };
 *    rknn_mmu_0: iommu@fdab9000 { 0xfdab9000, 0xfdaba000; GIC_SPI 110 };
 *    rknn_core_1: npu@fdac0000 { ... GIC_SPI 111 (GSIV 143),
 *      SRST_A_RKNN1, SRST_H_RKNN1, RK3588_PD_NPU1 };
 *    rknn_mmu_1: iommu@fdaca000 { 0xfdaca000; GIC_SPI 111 };
 *    rknn_core_2: npu@fdad0000 { ... GIC_SPI 112 (GSIV 144),
 *      SRST_A_RKNN2, SRST_H_RKNN2, RK3588_PD_NPU2 };
 *    rknn_mmu_2: iommu@fdada000 { 0xfdada000; GIC_SPI 112 };
 *
 *  Resources, in the order the driver reads them:
 *    memory 0     0xFDAB0000, 192 KiB: the three cores, core n at
 *                 +n * 0x10000, each with pc (+0x0), cna (+0x1000) and core
 *                 (+0x3000); IOMMU instances at +0x9000 and +0xA000 for
 *                 core 0, +0x1A000 for core 1, +0x2A000 for core 2
 *    interrupt 0  142, core 0 and its IOMMU
 *    interrupt 1  143, core 1 and its IOMMU
 *    interrupt 2  144, core 2 and its IOMMU
 *  One device owns all three cores, as on the RK3576 (RKCP3576).
 *
 *  _STA reports the device only while PD_NPU is on (PMU_PWR_STATUS bit 1
 *  clear), NPUTOP, NPU1 and NPU2 are on (PMU_REPAIR_STATUS bits 2, 3 and 4,
 *  the bits mainline's rockchip_pmu_domain_is_on() reads) and the NPU
 *  clocks are ungated (CLKGATE_CON27 bits 0, 2; CON28 bits 0, 2; CON29 bits
 *  0, 1, 4; CON30 bits 1, 6, 8).  A register access to a powered-down
 *  domain is an SError; this keeps a driver from ever being started against
 *  one.
 *
 *  _DSM, UUID 8599ea0d-52b6-41f1-993a-ce314872566c (the RK3576 one),
 *  revision 0:
 *    function 0  supported functions: 0x7
 *    function 1  soft-reset one core: Arg3 = Package () { core }, core 0, 1
 *                or 2.  Asserts the core's srst_a and srst_h for 10 us,
 *                then releases them: rocket_core_reset()'s sequence.
 *                core 0  SRST_A_RKNN0, SRST_H_RKNN0  SOFTRST_CON30 bits 6, 8
 *                core 1  SRST_A_RKNN1, SRST_H_RKNN1  SOFTRST_CON27 bits 0, 2
 *                core 2  SRST_A_RKNN2, SRST_H_RKNN2  SOFTRST_CON28 bits 0, 2
 *                (rst-rk3588.c).  Returns 0, or 1 for a bad core number.
 *                The CRU is shared by every block on the SoC, so it is not
 *                in _CRS.  The writes are masked (the upper half of each
 *                register is a write enable), so no other reset moves.
 *    function 2  the highest clock a driver may give the NPU, in Hz:
 *                1000000000 when Npu.c raised the rail to 850 mV and left
 *                the NPU GRF's PVTPLL running at its 1 GHz setting beside
 *                clk_npu_dsu0, else 0 (keep the clock as the firmware set
 *                it).  Arg3 is not used.  Read from the ring's own control
 *                registers, which Npu.c starts only after the rail read
 *                back.  The driver then moves the NPU to the ring with
 *                CLKSEL_CON(74) bit 0 (masked write 0x00010001) and back
 *                to clk_npu_dsu0 with 0x00010000.  A firmware without this
 *                function answers with the empty buffer of any function it
 *                does not have.
 *
 *  _CCA 0: the NPU is not cache coherent.
 *
 *  NOT RUN WITH ANY OPERATING SYSTEM.  It compiles.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("Npu.aml", "SSDT", 2, "RKCP  ", "RKNPU   ", 1)
{
  Scope (\_SB) {
    Device (NPU0) {
      Name (_HID, "RKCP3588")
      Name (_UID, 0)
      Name (_CCA, 0)

      // PMU_PWR_STATUS, 0xFD8D8000 + 0x180.  Read only.
      OperationRegion (PMUS, SystemMemory, 0xFD8D8180, 0x4)
      Field (PMUS, DWordAcc, NoLock, Preserve) {
        PSTA, 32
      }
      // PMU_REPAIR_STATUS, 0xFD8D8000 + 0x290.  Read only.
      OperationRegion (PMUR, SystemMemory, 0xFD8D8290, 0x4)
      Field (PMUR, DWordAcc, NoLock, Preserve) {
        PREP, 32
      }
      // CRU_CLKGATE_CON27..30, 0xFD7C0000 + 0x800 + 27 * 4.  Read only.
      OperationRegion (CRUG, SystemMemory, 0xFD7C086C, 0x10)
      Field (CRUG, DWordAcc, NoLock, Preserve) {
        GT27, 32,
        GT28, 32,
        GT29, 32,
        GT30, 32
      }
      // CRU_SOFTRST_CON27..30, 0xFD7C0000 + 0xA00 + 27 * 4.  Masked writes.
      OperationRegion (CRUR, SystemMemory, 0xFD7C0A6C, 0x10)
      Field (CRUR, DWordAcc, NoLock, WriteAsZeros) {
        SR27, 32,
        SR28, 32,
        SR29, 32,
        SR30, 32
      }

      // NPU GRF 0xFD5A2000: NPU_PVTPLL_CON0_L, CON0_H.  Read only.
      OperationRegion (NGRF, SystemMemory, 0xFD5A200C, 0x8)
      Field (NGRF, DWordAcc, NoLock, Preserve) {
        PVCL, 32,
        PVCH, 32
      }

      Method (_STA, 0, Serialized) {
        If (((PSTA & 0x2) == 0) &&
            ((PREP & 0x1C) == 0x1C) &&
            ((GT27 & 0x5) == 0) && ((GT28 & 0x5) == 0) &&
            ((GT29 & 0x13) == 0) && ((GT30 & 0x142) == 0)) {
          Return (0xF)
        }
        Return (0x0)
      }

      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFDAB0000, 0x30000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 142 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 143 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 144 }
      })

      Method (_DSM, 4, Serialized) {
        If (Arg0 == ToUUID ("8599ea0d-52b6-41f1-993a-ce314872566c")) {
          If (Arg2 == 0) {
            Return (Buffer () { 0x07 })
          }
          If (Arg2 == 1) {
            Local0 = DerefOf (Arg3[0])
            If (Local0 == 0) {
              SR30 = 0x01400140
              Stall (10)
              SR30 = 0x01400000
              Return (0)
            }
            If (Local0 == 1) {
              SR27 = 0x00050005
              Stall (10)
              SR27 = 0x00050000
              Return (0)
            }
            If (Local0 == 2) {
              SR28 = 0x00050005
              Stall (10)
              SR28 = 0x00050000
              Return (0)
            }
            Return (1)
          }
          If (Arg2 == 2) {
            // the domains on, PCLK_NPU_GRF (CON29 bit 13) running, then
            // ring and counter on, ring 1, length 12
            If ((_STA () == 0xF) && ((GT29 & 0x2000) == 0) &&
                ((PVCL & 0x703) == 0x103) && ((PVCH & 0x3F) == 12)) {
              Return (1000000000)
            }
            Return (0)
          }
        }
        Return (Buffer () { 0x00 })
      }
    }
  }
}
