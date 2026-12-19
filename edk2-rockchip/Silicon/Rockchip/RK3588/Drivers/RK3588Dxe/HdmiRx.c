/** @file
 *
 *  Leave the HDMI receiver clocked and out of reset for the OS.
 *
 *  Windows has no clock or reset driver for the RK3588, so the capture
 *  driver (woa-rockchip rk3xhdmirx, ACPI\RKCPDEE0) needs the block running
 *  when it starts. Pins are the board library's job; this opens what the
 *  mainline Linux node lists:
 *
 *  - arch/arm64/boot/dts/rockchip/rk3588-extra.dtsi: hdmi_receiver clocks
 *    ACLK_HDMIRX, CLK_HDMIRX_AUD, CLK_CR_PARA, PCLK_HDMIRX, CLK_HDMIRX_REF,
 *    PCLK_S_HDMIRX, HCLK_VO1; resets SRST_A_HDMIRX, SRST_P_HDMIRX,
 *    SRST_HDMIRX_REF, SRST_A_HDMIRX_BIU; power domain PD_VO1.
 *  - drivers/clk/rockchip/clk-rk3588.c: the gate, mux and divider bits.
 *  - drivers/clk/rockchip/rst-rk3588.c: the reset bits.
 *  - drivers/media/platform/synopsys/hdmirx/snps_hdmirx.c: cr_para must
 *    run at 24 MHz (hdmirx_phy_config).
 *
 *  PD_VO1 also holds both HDMI transmitters, so it is not switched here:
 *  this only checks it and logs. SRST_HDPTX0_HDMIRXPHY_SET is shared with
 *  the HDMI TX0 PHY and is left alone.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Soc.h>

#include "HdmiRx.h"

//
// clk.h: RK3588_CLKSEL_CON(x) = x * 4 + 0x300, CLKGATE_CON = + 0x800,
// SOFTRST_CON = + 0xa00; the PMU CRU is at CRU + 0x30000 (PMU1CRU_BASE).
// Every register takes a hiword write mask; gates and resets are
// set-to-disable / set-to-assert.
//
#define CRU_CLKSEL_CON(x)      ((x) * 4 + 0x300)
#define CRU_CLKGATE_CON(x)     ((x) * 4 + 0x800)
#define CRU_SOFTRST_CON(x)     ((x) * 4 + 0xA00)
#define HIWORD(Mask, Val)      (((UINT32)(Mask) << 16) | (UINT32)(Val))

//
// CLKGATE_CON(59):
//   0 aclk_hdcp1_root (parent of clk_hdmirx_ref, shared with HDMI TX)
//   1 aclk_hdmirx_root          2 hclk_vo1_root
//   4 pclk_vo1_root             5 pclk_vo1_s_root
//   6 aclk_hdcp1_pre            9 hclk_vo1
//  12 pclk_vo1grf
//
#define VO1_ROOT_GATES         (BIT0 | BIT1 | BIT2 | BIT4 | BIT5 | BIT6 | BIT9 | BIT12)

//
// CLKGATE_CON(61):
//   9 aclk_hdmirx    10 pclk_hdmirx    11 clk_hdmirx_ref
//  12 clk_hdmirx_aud_src  13 clk_hdmirx_aud_frac  14 clk_hdmirx_aud
//
#define HDMIRX_GATES61         (BIT9 | BIT10 | BIT11 | BIT12 | BIT13 | BIT14)

//
// CLKGATE_CON(65) bit 8: pclk_s_hdmirx.
//
#define HDMIRX_GATES65         BIT8

//
// clk_cr_para: PMU_CLKSEL_CON(15) mux bits 6:5 (0 = xin24m), divider bits
// 4:0 (0 = /1); gate PMU_CLKGATE_CON(4) bit 11.
//
#define CR_PARA_SEL_DIV_MASK   (0x3 << 5 | 0x1F)
#define CR_PARA_GATE           BIT11

//
// Resets: SOFTRST_CON(61) bits 9 A_HDMIRX, 10 P_HDMIRX, 11 HDMIRX_REF;
// SOFTRST_CON(59) bit 7 A_HDMIRX_BIU; SOFTRST_CON(65) bit 8 P_S_HDMIRX.
//
#define HDMIRX_RESETS61        (BIT9 | BIT10 | BIT11)
#define HDMIRX_RESETS59        BIT7
#define HDMIRX_RESETS65        BIT8

//
// PD_VO1: PMU repair status 0x290 bit 18, 1 = on (pm-domains.c
// rk3588_pm_domains[RK3588_PD_VO1], rockchip_pmu_domain_is_on).
//
#define PMU_REPAIR_STATUS      0x290
#define PD_VO1_ON              BIT18

#define HDMIRX_BASE            0xFDEE0000U

VOID
EFIAPI
HdmiRxPowerOn (
  VOID
  )
{
  UINT32  Repair;

  if (!FixedPcdGetBool (PcdHdmiRxSupported)) {
    return;
  }

  Repair = MmioRead32 (SYS_PMU_BASE + PMU_REPAIR_STATUS);
  if ((Repair & PD_VO1_ON) == 0) {
    DEBUG ((DEBUG_ERROR, "HDMIRX: PD_VO1 is off (repair 0x%x), left alone\n", Repair));
    return;
  }

  //
  // Clocks before the resets are released, as the Linux driver does.
  //
  MmioWrite32 (CRU_BASE + CRU_CLKGATE_CON (59), HIWORD (VO1_ROOT_GATES, 0));
  MmioWrite32 (PMU1CRU_BASE + CRU_CLKSEL_CON (15), HIWORD (CR_PARA_SEL_DIV_MASK, 0));
  MmioWrite32 (PMU1CRU_BASE + CRU_CLKGATE_CON (4), HIWORD (CR_PARA_GATE, 0));
  MmioWrite32 (CRU_BASE + CRU_CLKGATE_CON (61), HIWORD (HDMIRX_GATES61, 0));
  MmioWrite32 (CRU_BASE + CRU_CLKGATE_CON (65), HIWORD (HDMIRX_GATES65, 0));

  //
  // One reset pulse, so the OS starts from a known state.
  //
  MmioWrite32 (CRU_BASE + CRU_SOFTRST_CON (59), HIWORD (HDMIRX_RESETS59, HDMIRX_RESETS59));
  MmioWrite32 (CRU_BASE + CRU_SOFTRST_CON (61), HIWORD (HDMIRX_RESETS61, HDMIRX_RESETS61));
  MmioWrite32 (CRU_BASE + CRU_SOFTRST_CON (65), HIWORD (HDMIRX_RESETS65, HDMIRX_RESETS65));
  gBS->Stall (20);
  MmioWrite32 (CRU_BASE + CRU_SOFTRST_CON (65), HIWORD (HDMIRX_RESETS65, 0));
  MmioWrite32 (CRU_BASE + CRU_SOFTRST_CON (61), HIWORD (HDMIRX_RESETS61, 0));
  MmioWrite32 (CRU_BASE + CRU_SOFTRST_CON (59), HIWORD (HDMIRX_RESETS59, 0));
  gBS->Stall (20);

  DEBUG ((
    DEBUG_INFO,
    "HDMIRX: on, gate59 0x%x gate61 0x%x gate65 0x%x pmugate4 0x%x sel128 0x%x pmusel15 0x%x\n",
    MmioRead32 (CRU_BASE + CRU_CLKGATE_CON (59)),
    MmioRead32 (CRU_BASE + CRU_CLKGATE_CON (61)),
    MmioRead32 (CRU_BASE + CRU_CLKGATE_CON (65)),
    MmioRead32 (PMU1CRU_BASE + CRU_CLKGATE_CON (4)),
    MmioRead32 (CRU_BASE + CRU_CLKSEL_CON (128)),
    MmioRead32 (PMU1CRU_BASE + CRU_CLKSEL_CON (15))
    ));
}
