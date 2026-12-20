/** @file
 *
 *  Secondary System Description Table (SSDT): the RK3588 video decoder
 *  cores (rkvdec0/1, VDPU381) and the AV1 decoder (av1d, a Verisilicon
 *  block) for the Windows driver in woa-rockchip (drivers/video/vdpu383,
 *  the VDPU381 and VPU981 variants).
 *
 *  Installed only when "Video decoder (experimental)" is enabled in setup
 *  (PcdAcpiVdec) on a board that sets PcdAcpiVdecSupported:
 *  AcpiPlatformDxe skips any SSDT with OEM table ID "RKVDEC" otherwise.
 *  RK3588Dxe powers the decoder domains and sets its clocks under the same
 *  condition (Vdec.c); nothing here changes any of that.
 *
 *  From mainline rk3588-base.dtsi:
 *
 *    vdec0: video-codec@fdc38000 {
 *      reg = <0x0 0xfdc38000 0x0 0x100>,      "link"
 *            <0x0 0xfdc38100 0x0 0x500>,      "function"
 *            <0x0 0xfdc38600 0x0 0x100>;      "cache"
 *      interrupts = <GIC_SPI 95 IRQ_TYPE_LEVEL_HIGH 0>;      GSIV 127
 *      power-domains = <&power RK3588_PD_RKVDEC0>;
 *      sram = <&vdec0_sram>;
 *    };
 *    vdec0_mmu: iommu@fdc38700 {
 *      reg = <0x0 0xfdc38700 0x0 0x40>, <0x0 0xfdc38740 0x0 0x40>;
 *      interrupts = <GIC_SPI 96 IRQ_TYPE_LEVEL_HIGH 0>;      GSIV 128
 *    };
 *    vdec1: video-codec@fdc40000 { ... GIC_SPI 97 (GSIV 129) };
 *    vdec1_mmu: iommu@fdc40700 { ... GIC_SPI 98 (GSIV 130) };
 *    system_sram2: sram@ff001000 {
 *      vdec0_sram: codec-sram@0     { reg = <0x0 0x78000>; };
 *      vdec1_sram: codec-sram@78000 { reg = <0x78000 0x77000>; };
 *    };
 *
 *  Resources, in the order the driver reads them (core 0 first, in the
 *  RK3576 VDPU383 order, so a driver that knows one core reads core 0):
 *    memory 0     0xFDC38000, 4 KiB: core 0 link, function and cache
 *                 registers and both its IOMMU instances
 *    interrupt 0  127, core 0
 *    interrupt 1  128, core 0 IOMMU
 *    memory 1     0xFF001000, 480 KiB: core 0's SRAM (row buffers)
 *    memory 2     0xFDC40000, 4 KiB: core 1
 *    interrupt 2  129, core 1
 *    interrupt 3  130, core 1 IOMMU
 *    memory 3     0xFF079000, 476 KiB: core 1's SRAM
 *  One device owns both cores, as one owns the three NPU cores, so that a
 *  reference picture can be mapped into both IOMMUs by one driver.
 *
 *  _STA reports the device only while PD_VCODEC is on (PMU_PWR_STATUS bit 2
 *  clear), PD_VDPU and PD_RKVDEC0 are on (PMU_REPAIR_STATUS bits 9 and 7)
 *  and core 0's clocks are ungated (CLKGATE_CON40 bits 0-9, CON44 bits 0,
 *  1, 2, 5).  A register access to a powered-down domain is an SError;
 *  this keeps a driver from ever being started against one.  Core 1 is
 *  asked about with _DSM function 2.
 *
 *  _DSM, UUID 3f6b3a1c-5d0e-4f43-9a51-0e2bd7f3a381, revision 0:
 *    function 0  supported functions: 0x7
 *    function 1  reset one core: Arg3 = Package () { core }, core 0 or 1.
 *                rkvdec2_reset()'s order: bus idle request on the core's
 *                domain (PMU_REQ bit 6 or 7, wait for ACK and IDLE), the
 *                core's resets asserted for 10 us and released (core 0
 *                SOFTRST_CON40 bits 3-9: H/A_RKVDEC0, their NIUs, CA,
 *                HEVC_CA, CORE; core 1 SOFTRST_CON41 bits 2-8), the idle
 *                request released.  The CCU reset (CON40 bit 2) is shared
 *                and left alone.  Returns 0, 1 for a bad core number, 2
 *                when the bus did not go idle (nothing was reset).
 *                The IOMMU of the core is reset with it: the driver
 *                programs it again afterwards.
 *    function 2  core status: Arg3 = Package () { core }; 1 when the
 *                core's domain is on and its clocks are ungated, else 0.
 *  The CRU and PMU are shared by every block on the SoC, so they are not
 *  in _CRS.  CRU writes are masked (the upper half of each register is a
 *  write enable), so no other reset moves.
 *
 *  _CCA 0: the decoder is not cache coherent.
 *
 *  The AV1 decoder, \_SB.AV1D (_HID RKCP0981), from rk3588-base.dtsi:
 *
 *    av1d: video-codec@fdc70000 {
 *      reg = <0x0 0xfdc70000 0x0 0x800>;
 *      interrupts = <GIC_SPI 108 IRQ_TYPE_LEVEL_HIGH 0>;     GSIV 140
 *      clocks = <&cru ACLK_AV1>, <&cru PCLK_AV1>;
 *      power-domains = <&power RK3588_PD_AV1>;
 *      resets = <&cru SRST_A_AV1>, <&cru SRST_P_AV1>,
 *               <&cru SRST_A_AV1_BIU>, <&cru SRST_P_AV1_BIU>;
 *    };
 *    av1d_mmu: iommu@fdca0000 {
 *      compatible = "rockchip,rk3588-av1-iommu", "verisilicon,iommu-1.2";
 *      reg = <0x0 0xfdca0000 0x0 0x600>;
 *      interrupts = <GIC_SPI 109 IRQ_TYPE_LEVEL_HIGH 0>;     GSIV 141
 *    };
 *
 *  Resources: memory 0 the decoder (0x800), interrupt 0 the decoder,
 *  interrupt 1 its IOMMU, memory 1 the IOMMU (0x600).  _STA reports it
 *  while PD_VCODEC is on, PD_VDPU and PD_AV1 are on (PMU_REPAIR_STATUS
 *  bits 9 and 11) and its clocks are ungated (CLKGATE_CON68 bits 0-5,
 *  CON44 bits 0 and 2: aclk/hclk_vdpu_root, the parents of its _pre links).
 *  CRST (0) resets it as \_SB.VDEC.CRST resets a core: bus idle request on
 *  PD_AV1 (PMU_REQ bit 9), SOFTRST_CON68 bits 1, 2, 4, 5 (A_AV1_BIU,
 *  A_AV1, P_AV1_BIU, P_AV1; rst-rk3588.c) asserted for 10 us and released,
 *  idle request released; its IOMMU is reset with it.  Returns 0, 1 for an
 *  argument other than 0, 2 when the bus did not go idle.
 *
 *  NOT RUN WITH ANY OPERATING SYSTEM.  It compiles.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("Vdec.aml", "SSDT", 2, "RKCP  ", "RKVDEC  ", 1)
{
  Scope (\_SB) {
    Device (VDEC) {
      Name (_HID, "RKCP0381")
      Name (_UID, 0)
      Name (_CCA, 0)

      // PMU_REQ (0x10C), ACK (0x118), IDLE (0x120), 0xFD8D8000 + 0x10C.
      OperationRegion (PMUI, SystemMemory, 0xFD8D810C, 0x18)
      Field (PMUI, DWordAcc, NoLock, WriteAsZeros) {
        PREQ, 32,
        Offset (0x0C),
        PACK, 32,
        Offset (0x14),
        PIDL, 32
      }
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
      // CRU_CLKGATE_CON40..44, 0xFD7C0000 + 0x800 + 40 * 4.  Read only.
      OperationRegion (CRUG, SystemMemory, 0xFD7C08A0, 0x14)
      Field (CRUG, DWordAcc, NoLock, Preserve) {
        GT40, 32,
        GT41, 32,
        Offset (0x10),
        GT44, 32
      }
      // CRU_SOFTRST_CON40..41, 0xFD7C0000 + 0xA00 + 40 * 4.  Masked writes.
      OperationRegion (CRUR, SystemMemory, 0xFD7C0AA0, 0x8)
      Field (CRUR, DWordAcc, NoLock, WriteAsZeros) {
        SR40, 32,
        SR41, 32
      }

      // Core Arg0 powered and clocked: 1, else 0.
      Method (CORE, 1, Serialized) {
        If (((PSTA & 0x4) != 0) || ((PREP & 0x200) == 0) || ((GT44 & 0x27) != 0)) {
          Return (0)
        }
        If (Arg0 == 0) {
          If (((PREP & 0x80) != 0) && ((GT40 & 0x3FF) == 0)) {
            Return (1)
          }
        }
        If (Arg0 == 1) {
          If (((PREP & 0x100) != 0) && ((GT41 & 0x1FF) == 0)) {
            Return (1)
          }
        }
        Return (0)
      }

      // Wait until (PACK & Arg0) and (PIDL & Arg0) both equal Arg1: 1, or
      // 0 after 1000 * 10 us.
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

      // Reset core Arg0: the bus idle bit and the reset bits of the core.
      Method (CRST, 1, Serialized) {
        If (Arg0 == 0) {
          Local0 = 0x40         // PD_RKVDEC0 idle bit 6
          Local1 = 0x3F8        // SOFTRST_CON40 bits 3-9
        } ElseIf (Arg0 == 1) {
          Local0 = 0x80         // PD_RKVDEC1 idle bit 7
          Local1 = 0x1FC        // SOFTRST_CON41 bits 2-8
        } Else {
          Return (1)
        }

        PREQ = (Local0 << 16) | Local0
        If (WIDL (Local0, Local0) == 0) {
          PREQ = Local0 << 16
          Return (2)
        }

        If (Arg0 == 0) {
          SR40 = (Local1 << 16) | Local1
          Stall (10)
          SR40 = Local1 << 16
        } Else {
          SR41 = (Local1 << 16) | Local1
          Stall (10)
          SR41 = Local1 << 16
        }

        PREQ = Local0 << 16
        WIDL (Local0, 0)
        Return (0)
      }

      Method (_STA, 0, Serialized) {
        If (CORE (0) == 1) {
          Return (0xF)
        }
        Return (0x0)
      }

      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFDC38000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 127 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 128 }
        Memory32Fixed (ReadWrite, 0xFF001000, 0x78000)
        Memory32Fixed (ReadWrite, 0xFDC40000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 129 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 130 }
        Memory32Fixed (ReadWrite, 0xFF079000, 0x77000)
      })

      Method (_DSM, 4, Serialized) {
        If (Arg0 == ToUUID ("3f6b3a1c-5d0e-4f43-9a51-0e2bd7f3a381")) {
          If (Arg2 == 0) {
            Return (Buffer () { 0x07 })
          }
          If (Arg2 == 1) {
            Return (CRST (DerefOf (Arg3[0])))
          }
          If (Arg2 == 2) {
            Return (CORE (DerefOf (Arg3[0])))
          }
        }
        Return (Buffer () { 0x00 })
      }
    }

    Device (AV1D) {
      Name (_HID, "RKCP0981")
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
      // CRU_CLKGATE_CON44 and CON68 (0xFD7C0000 + 0x800 + n * 4).  Read only.
      OperationRegion (CRG4, SystemMemory, 0xFD7C08B0, 0x4)
      Field (CRG4, DWordAcc, NoLock, Preserve) {
        GT44, 32
      }
      OperationRegion (CRG6, SystemMemory, 0xFD7C0910, 0x4)
      Field (CRG6, DWordAcc, NoLock, Preserve) {
        GT68, 32
      }
      // CRU_SOFTRST_CON68 (0xFD7C0000 + 0xA00 + 68 * 4).  Masked writes.
      OperationRegion (CRR6, SystemMemory, 0xFD7C0B10, 0x4)
      Field (CRR6, DWordAcc, NoLock, WriteAsZeros) {
        SR68, 32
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
        PREQ = 0x02000200        // PD_AV1 idle request, bit 9
        If (WIDL (0x200, 0x200) == 0) {
          PREQ = 0x02000000
          Return (2)
        }
        SR68 = 0x00360036        // SOFTRST_CON68 bits 1, 2, 4, 5
        Stall (10)
        SR68 = 0x00360000
        PREQ = 0x02000000
        WIDL (0x200, 0)
        Return (0)
      }

      Method (_STA, 0, Serialized) {
        If (((PSTA & 0x4) != 0) || ((PREP & 0xA00) != 0xA00) || ((GT68 & 0x3F) != 0) ||
            ((GT44 & 0x5) != 0)) {
          Return (0x0)
        }
        Return (0xF)
      }

      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFDC70000, 0x800)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 140 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 141 }
        Memory32Fixed (ReadWrite, 0xFDCA0000, 0x600)
      })
    }
  }
}
