/** @file
 *
 *  Power up one RK3588 video encoder core (rkvenc0, VEPU580) for an OS
 *  driver that has no clock or power-domain framework (Windows,
 *  woa-rockchip drivers/video/rkvenc).
 *
 *  Runs once, at the first ReadyToBoot, only when the board sets
 *  PcdAcpiVencSupported, "Video encoder (experimental)" is enabled in setup
 *  (PcdAcpiVenc) and the firmware hands the OS ACPI tables.  With any of
 *  those missing nothing in here touches the hardware, and AcpiPlatformDxe
 *  does not install the encoder's SSDT (Venc.asl) either.
 *
 *  Taken from mainline Linux:
 *
 *    clk-rk3588.c
 *      CLKSEL_CON(102) [1:0] hclk_rkvenc0_root mux (200m 100m 50m 24m),
 *                      [8:7] aclk_rkvenc0_root mux (gpll cpll npll),
 *                      [6:2] div,
 *                      [15:14] clk_rkvenc0_core mux (gpll cpll aupll npll),
 *                      [13:9] div
 *      CLKGATE_CON(47) bits 0-6: hclk/aclk_rkvenc0_root, their BIUs,
 *                      hclk/aclk_rkvenc0, clk_rkvenc0_core
 *    rst-rk3588.c: SOFTRST_CON(47) bits 2-6 (H/A_RKVENC0_BIU, H/A_RKVENC0,
 *                  RKVENC0_CORE)
 *    pm-domains.c, rk3588_pm_domains[] and rk3588_pmu:
 *      PD_VCODEC  pwr bit 2, PWR_STATUS bit 2 (1 = off), no repair status,
 *                 no bus idle; its supply vdd_vdenc_s0 is always on and set
 *                 to 750 mV by the board library
 *      PD_VENC0   pwr bit 6, mem status bit 14, repair bit 5, idle bit 4;
 *                 a child of PD_VCODEC
 *    powered in rockchip_pd_power()'s order, as Vdec.c does.
 *
 *  Rates: Rockchip's device tree assigns 500 MHz to aclk and 800 MHz to the
 *  core. The parent is GPLL or CPLL, the divider the smallest that does not
 *  exceed that. With GPLL 1188 MHz and CPLL 1500 MHz: aclk 500, core
 *  750 MHz. hclk 200 MHz.
 *
 *  Afterwards, reads only: the core's version register (0x5060030B in the
 *  TRM) and the status word of its two IOMMU instances (0 is expected).
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/CruLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Soc.h>
#include <VarStoreData.h>

#include "RK3588DxeFormSetGuid.h"
#include "Vdec.h"
#include "Venc.h"

/* rk3588_pmu in pm-domains.c, PMU at 0xfd8d8000. */
#define PMU_PWR            (SYS_PMU_BASE + 0x14C)
#define PMU_PWR_STATUS     (SYS_PMU_BASE + 0x180)
#define PMU_REQ            (SYS_PMU_BASE + 0x10C)
#define PMU_ACK            (SYS_PMU_BASE + 0x118)
#define PMU_IDLE           (SYS_PMU_BASE + 0x120)
#define PMU_MEM_PWR        (SYS_PMU_BASE + 0x1A0)
#define PMU_CHAIN_STATUS   (SYS_PMU_BASE + 0x1F0)
#define PMU_MEM_STATUS     (SYS_PMU_BASE + 0x1F8)
#define PMU_REPAIR_STATUS  (SYS_PMU_BASE + 0x290)

#define PD_VCODEC_PWR  BIT2                  /* PWR and PWR_STATUS (1 = off) */

#define CRU_CLKSEL(n)   (CRU_BASE + 0x300 + (n) * 4)
#define CRU_GATE(n)     (CRU_BASE + 0x800 + (n) * 4)
#define CRU_SOFTRST(n)  (CRU_BASE + 0xA00 + (n) * 4)

#define MUX_GPLL  0
#define MUX_CPLL  1

#define ACLK_HZ  500000000U
#define CORE_HZ  800000000U

#define VENC0_BASE        0xFDBD0000UL
#define VENC_VERSION      0x0000
#define VENC_MMU0_STATUS  (0xF000 + 0x04)
#define VENC_MMU1_STATUS  (0xF040 + 0x04)

#define POLL_TIMEOUT_US  10000

/* PD_VENC0 in the PMU registers */
#define VENC0_PWR     BIT6                   /* PWR and MEM_PWR */
#define VENC0_MEM     BIT14                  /* MEM_STATUS (1 = off), CHAIN_STATUS (1 = on) */
#define VENC0_REPAIR  BIT5                   /* REPAIR_STATUS: 1 = on */
#define VENC0_IDLE    BIT4                   /* REQ / ACK / IDLE */

STATIC
BOOLEAN
PollBits (
  IN UINTN   Address,
  IN UINT32  Mask,
  IN UINT32  Want
  )
{
  UINTN  Elapsed;

  for (Elapsed = 0; Elapsed < POLL_TIMEOUT_US; Elapsed++) {
    if ((MmioRead32 (Address) & Mask) == Want) {
      return TRUE;
    }

    MicroSecondDelay (1);
  }

  return FALSE;
}

VOID
EFIAPI
SetupVencVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  if (!FixedPcdGetBool (PcdAcpiVencSupported)) {
    return;
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (
                  L"AcpiVenc",
                  &gRK3588DxeFormSetGuid,
                  NULL,
                  &Size,
                  &Var8
                  );
  if (SettingDefaultChanged (L"AcpiVencDefault", FixedPcdGet8 (PcdAcpiVencDefault)) ||
      EFI_ERROR (Status) || (Var8 > 1))
  {
    Status = PcdSet8S (PcdAcpiVenc, FixedPcdGet8 (PcdAcpiVencDefault));
    ASSERT_EFI_ERROR (Status);
  }
}

/* The smallest divider (1..32) that brings Parent to Max or below. */
STATIC
UINT32
VencDiv (
  IN UINT32  Parent,
  IN UINT32  Max
  )
{
  UINT32  Div;

  Div = (Parent + Max - 1) / Max;
  if (Div == 0) {
    Div = 1;
  }

  if (Div > 32) {
    Div = 32;
  }

  return Div;
}

/*
 * The faster of GPLL / n and CPLL / n that does not exceed Max: the mux
 * value (MUX_GPLL or MUX_CPLL, the first two parents of every clock here)
 * and the divider field (divider - 1).
 */
STATIC
UINT32
VencPick (
  IN  UINT32  Gpll,
  IN  UINT32  Cpll,
  IN  UINT32  Max,
  OUT UINT32  *Mux,
  OUT UINT32  *DivField
  )
{
  UINT32  GDiv;
  UINT32  CDiv;

  GDiv = VencDiv (Gpll, Max);
  CDiv = VencDiv (Cpll, Max);
  if ((Cpll / CDiv) > (Gpll / GDiv)) {
    *Mux      = MUX_CPLL;
    *DivField = CDiv - 1;
    return Cpll / CDiv;
  }

  *Mux      = MUX_GPLL;
  *DivField = GDiv - 1;
  return Gpll / GDiv;
}

STATIC
VOID
VencSetClocks (
  VOID
  )
{
  UINT32  Gpll;
  UINT32  Cpll;
  UINT32  Mux;
  UINT32  Div;
  UINT32  Aclk;
  UINT32  Core;
  UINT32  V102;

  Gpll = HAL_CRU_ClkGetFreq (PLL_GPLL);
  Cpll = HAL_CRU_ClkGetFreq (PLL_CPLL);

  /* hclk mux 0: clk_200m_src */
  Aclk  = VencPick (Gpll, Cpll, ACLK_HZ, &Mux, &Div);
  V102  = (Mux << 7) | (Div << 2);
  Core  = VencPick (Gpll, Cpll, CORE_HZ, &Mux, &Div);
  V102 |= (Mux << 14) | (Div << 9);
  MmioWrite32 (CRU_CLKSEL (102), (0xFFFFU << 16) | V102);

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: VENC: gpll %u Hz, cpll %u Hz -> aclk %u, core %u Hz; CLKSEL_CON102=0x%08x\n",
    Gpll,
    Cpll,
    Aclk,
    Core,
    MmioRead32 (CRU_CLKSEL (102))
    ));
}

/* rockchip_pmu_set_idle_request(false). */
STATIC
BOOLEAN
VencIdleRelease (
  VOID
  )
{
  MmioWrite32 (PMU_REQ, VENC0_IDLE << 16);
  if (!PollBits (PMU_ACK, VENC0_IDLE, 0) || !PollBits (PMU_IDLE, VENC0_IDLE, 0)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: VENC: venc0 bus did not leave idle (ACK=0x%08x IDLE=0x%08x)\n",
      MmioRead32 (PMU_ACK),
      MmioRead32 (PMU_IDLE)
      ));
    return FALSE;
  }

  return TRUE;
}

/* rockchip_pmu_domain_mem_reset(). */
STATIC
BOOLEAN
VencMemReset (
  VOID
  )
{
  if (!PollBits (PMU_CHAIN_STATUS, VENC0_MEM, VENC0_MEM)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VENC: venc0 chain status not on (0x%08x)\n", MmioRead32 (PMU_CHAIN_STATUS)));
    return FALSE;
  }

  MicroSecondDelay (20);

  MmioWrite32 (PMU_MEM_PWR, (VENC0_PWR << 16) | VENC0_PWR);
  if (!PollBits (PMU_MEM_STATUS, VENC0_MEM, VENC0_MEM)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VENC: venc0 memory did not go off (0x%08x)\n", MmioRead32 (PMU_MEM_STATUS)));
    return FALSE;
  }

  MmioWrite32 (PMU_MEM_PWR, VENC0_PWR << 16);
  if (!PollBits (PMU_MEM_STATUS, VENC0_MEM, 0)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VENC: venc0 memory did not come on (0x%08x)\n", MmioRead32 (PMU_MEM_STATUS)));
    return FALSE;
  }

  return TRUE;
}

STATIC
BOOLEAN
VencDomainOn (
  VOID
  )
{
  BOOLEAN  MemWasOn;

  if ((MmioRead32 (PMU_REPAIR_STATUS) & VENC0_REPAIR) != 0) {
    if ((MmioRead32 (PMU_IDLE) & VENC0_IDLE) == 0) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: VENC: venc0 was already on\n"));
      return TRUE;
    }

    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VENC: venc0 was already on with its bus idle, releasing it\n"));
    return VencIdleRelease ();
  }

  MemWasOn = (MmioRead32 (PMU_MEM_STATUS) & VENC0_MEM) == 0;

  MmioWrite32 (PMU_PWR, VENC0_PWR << 16);

  if (MemWasOn && !VencMemReset ()) {
    return FALSE;
  }

  if (!PollBits (PMU_REPAIR_STATUS, VENC0_REPAIR, VENC0_REPAIR)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: VENC: venc0 did not come up (REPAIR=0x%08x MEM=0x%08x)\n",
      MmioRead32 (PMU_REPAIR_STATUS),
      MmioRead32 (PMU_MEM_STATUS)
      ));
    return FALSE;
  }

  return VencIdleRelease ();
}

VOID
EFIAPI
VencPowerOn (
  VOID
  )
{
  if (!FixedPcdGetBool (PcdAcpiVencSupported) || (PcdGet8 (PcdAcpiVenc) == 0) ||
      ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_ACPI) == 0))
  {
    return;
  }

  VencSetClocks ();
  MmioWrite32 (CRU_GATE (47), 0x7FU << 16);
  /* released already after a reset; the write is for certainty */
  MmioWrite32 (CRU_SOFTRST (47), 0x7CU << 16);

  if ((MmioRead32 (PMU_PWR_STATUS) & PD_VCODEC_PWR) != 0) {
    MmioWrite32 (PMU_PWR, PD_VCODEC_PWR << 16);
    if (!PollBits (PMU_PWR_STATUS, PD_VCODEC_PWR, 0)) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: VENC: vcodec did not come up (PWR_STATUS=0x%08x)\n", MmioRead32 (PMU_PWR_STATUS)));
      return;
    }
  }

  if (!VencDomainOn ()) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VENC: not powered, encoder left off\n"));
    return;
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: VENC: version=0x%08x mmu status=0x%08x/0x%08x\n",
    MmioRead32 (VENC0_BASE + VENC_VERSION),
    MmioRead32 (VENC0_BASE + VENC_MMU0_STATUS),
    MmioRead32 (VENC0_BASE + VENC_MMU1_STATUS)
    ));
}
