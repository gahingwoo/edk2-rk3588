/** @file
 *
 *  RK3588 non-secure watchdog (WDT0, WDT_NS) as described by the WDAT
 *  (AcpiTables/Wdat.aslc) and prepared by AcpiPlatformDxe (Watchdog.c).
 *  Ported from edk2-rk3576's RK3576Wdat.h; the block is the same.
 *
 *  Register sources:
 *    WDT_NS          rk3588-base.dtsi watchdog@feaf0000 ("snps,dw-wdt"),
 *                    TF-A rk3588_def.h WDT_NS_BASE.
 *    CRU gate/reset  CRU_GATE_CON15 and CRU_SOFTRST_CON15, bits 0 and 1:
 *                    PCLK_WDT0 / TCLK_WDT0 and SRST_P_WDT0 / SRST_T_WDT0 in
 *                    mainline clk-rk3588.c and rst-rk3588.c.  TCLK_WDT0 is a
 *                    gate on xin24m.
 *    CRU_GLB_RST_CON, CRU_GLB_RST_ST: TF-A rk3588 soc.h.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK3588_WDAT_H_
#define RK3588_WDAT_H_

#define RK3588_WDT_NS_BASE  0xFEAF0000

#define RK3588_WDT_CR    0x00
#define RK3588_WDT_TORR  0x04
#define RK3588_WDT_CCVR  0x08
#define RK3588_WDT_CRR   0x0C

#define RK3588_WDT_CR_EN        0x1
#define RK3588_WDT_CR_RMOD      0x2
#define RK3588_WDT_CR_PULSE_8   (0x2 << 2)    // the reset value of the field
#define RK3588_WDT_CR_RUN       (RK3588_WDT_CR_PULSE_8 | RK3588_WDT_CR_RMOD | RK3588_WDT_CR_EN)
#define RK3588_WDT_CRR_RESTART  0x76
#define RK3588_WDT_TOP          15            // 2^31 tclk cycles, 89.5 s at 24 MHz

#define RK3588_CRU_BASE              0xFD7C0000
#define RK3588_CRU_GATE_CON15        (RK3588_CRU_BASE + 0x083C)
#define RK3588_CRU_SOFTRST_CON15     (RK3588_CRU_BASE + 0x0A3C)
#define RK3588_CRU_GLB_RST_ST        (RK3588_CRU_BASE + 0x0C04)
#define RK3588_CRU_GLB_RST_CON       (RK3588_CRU_BASE + 0x0C10)

#define RK3588_WDT0_CLK_BITS         0x3U
#define RK3588_WDT0_SRST_ASSERT      ((0x3U << 16) | 0x3U)
#define RK3588_WDT0_SRST_DEASSERT    (0x3U << 16)

//
// Declared countdown: 1 s per count, 60..600 counts.  See Wdat.aslc for why
// the hardware period is fixed at about 179 s regardless.
//
#define RK3588_WDAT_TIMER_PERIOD_MS  1000
#define RK3588_WDAT_MIN_COUNT        60
#define RK3588_WDAT_MAX_COUNT        600

//
// Scratch words.  Wdat.aslc writes their addresses as
// RK3588_WDAT_SCRATCH_TAG + offset; AcpiPlatformDxe replaces the tag
// with the physical address of a page it reserves, before the table is
// installed.
//
#define RK3588_WDAT_SCRATCH_TAG        0xFFFF574400000000ULL   // "WD" marker
#define RK3588_WDAT_SCRATCH_TAG_MASK   0xFFFFFFFF00000000ULL
#define RK3588_WDAT_SCRATCH_STATUS     0x0   // bit 0: always 0, the cause is not known
#define RK3588_WDAT_SCRATCH_COUNTDOWN  0x4   // the count Windows set
#define RK3588_WDAT_SCRATCH_REBOOT     0x8   // always 1
#define RK3588_WDAT_SCRATCH_SIZE       0xC

#endif // RK3588_WDAT_H_
