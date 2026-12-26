/** @file
 *
 *  Power up the RK3588 video decoder cores (rkvdec0/1, VDPU381) and the
 *  AV1 decoder (av1d) for an OS driver that has no clock or power-domain
 *  framework (Windows, woa-rockchip drivers/video/vdpu383, its VDPU381 and
 *  VPU981 variants).
 *
 *  Runs once, at the first ReadyToBoot, only when the board sets
 *  PcdAcpiVdecSupported, "Video decoder (experimental)" is enabled in setup
 *  (PcdAcpiVdec) and the firmware hands the OS ACPI tables.  With any of
 *  those missing nothing in here touches the hardware, and AcpiPlatformDxe
 *  does not install the decoder's SSDT (Vdec.asl) either.
 *
 *  Everything below is taken from mainline Linux 7.4:
 *
 *    rk3588-base.dtsi, vdec0: video-codec@fdc38000, vdec1 @fdc40000
 *      clocks          ACLK_RKVDEC0, HCLK_RKVDEC0, CLK_RKVDEC0_CA,
 *                      CLK_RKVDEC0_CORE, CLK_RKVDEC0_HEVC_CA (and the
 *                      RKVDEC1 ones)
 *      assigned rates  aclk 800 MHz, core 600 MHz, cabac 600 MHz,
 *                      hevc_cabac 1000 MHz
 *      power-domains   RK3588_PD_RKVDEC0 / RK3588_PD_RKVDEC1, children of
 *                      PD_VDPU (and listed under PD_VCODEC as well)
 *
 *    clk-rk3588.c
 *      CLKSEL_CON(89) [8:7] aclk_rkvdec0_root mux (gpll cpll aupll spll),
 *                     [6:2] div
 *      CLKSEL_CON(90) [5] clk_rkvdec0_ca mux (gpll cpll), [4:0] div;
 *                     [12:11] clk_rkvdec0_hevc_ca mux (gpll cpll npll 1000m),
 *                     [10:6] div
 *      CLKSEL_CON(91) [5] clk_rkvdec0_core mux (gpll cpll), [4:0] div
 *      CLKSEL_CON(93) [8:7] aclk_rkvdec1_root mux (gpll cpll aupll npll),
 *                     [6:2] div; [14] clk_rkvdec1_ca mux, [13:9] div
 *      CLKSEL_CON(94) [6:5] clk_rkvdec1_hevc_ca mux, [4:0] div;
 *                     [12] clk_rkvdec1_core mux, [11:7] div
 *      CLKGATE_CON(40) bits 0-9: hclk/aclk_rkvdec0_root, aclk_rkvdec_ccu,
 *                     hclk/aclk_rkvdec0, hclk/aclk_rkvdec0_pre, ca,
 *                     hevc_ca, core
 *      CLKGATE_CON(41) bits 0-8: the same for rkvdec1 (no ccu)
 *      CLKGATE_CON(44) bit 0 aclk_vdpu_root, 1 aclk_vdpu_low_root,
 *                     2 hclk_vdpu_root, 5 aclk_vdpu_low_pre (the parents
 *                     the _pre link gates hang off)
 *
 *    rst-rk3588.c: SOFTRST_CON(40) bits 2-9 (A_RKVDEC_CCU, H/A_RKVDEC0 and
 *                  their NIUs, RKVDEC0_CA, _HEVC_CA, _CORE), SOFTRST_CON(41)
 *                  bits 2-8 (the same for rkvdec1)
 *
 *    pm-domains.c, rk3588_pm_domains[] and rk3588_pmu:
 *      PD_VCODEC  pwr bit 2, PWR_STATUS bit 2 (1 = off), no repair status,
 *                 no bus idle; its supply vdd_vdenc_s0 (RK806 BUCK4) is
 *                 always on and set to 750 mV by the board library
 *      PD_VDPU    pwr bit 10, mem status bit 18, repair bit 9, idle bit 8
 *      PD_RKVDEC0 pwr bit 8,  mem status bit 16, repair bit 7, idle bit 6
 *      PD_RKVDEC1 pwr bit 9,  mem status bit 17, repair bit 8, idle bit 7
 *     powered parent first in rockchip_pd_power()'s order, as Npu.c does.
 *
 *  Rates: the parent is GPLL or CPLL (never the audio or NPU PLLs, which
 *  other drivers retune), the divider the smallest that does not exceed the
 *  rate mainline assigns, from the PLL rates read back.  With GPLL 1188 MHz
 *  and CPLL 1500 MHz: aclk 750, core 594, cabac 594, hevc_cabac 750 MHz
 *  (mainline's 1000 MHz comes from clk_1000m_src, which is not ours to
 *  depend on).  hclk roots and aclk_vdpu_root keep their muxes: mainline
 *  does not assign them.
 *
 *  Core 1 is powered too, for the dual-core stage; core 0 failing stops
 *  everything, core 1 failing only core 1 (the SSDT's _STA needs core 0).
 *
 *  The AV1 decoder (av1d, mainline rk3588-base.dtsi, clk-rk3588.c,
 *  rst-rk3588.c, pm-domains.c):
 *    clocks          ACLK_AV1 (aclk_av1_root: CLKSEL_CON(163) [6:5] mux
 *                    gpll cpll aupll, [4:0] div), PCLK_AV1 (pclk_av1_root:
 *                    [8:7] mux 200m 100m 50m 24m); assigned 400 MHz both
 *    gates           CLKGATE_CON(68) bits 0-5 (aclk/pclk roots, _pre links,
 *                    aclk_av1, pclk_av1)
 *    resets          SOFTRST_CON(68) bits 1, 2, 4, 5
 *    PD_AV1          pwr bit 12, mem status bit 20, repair bit 11, idle
 *                    bit 9; a child of PD_VDPU
 *  aclk from GPLL or CPLL at no more than 400 MHz (GPLL 1188 MHz: 396),
 *  pclk 200 MHz (its fastest parent).  The AV1 decoder failing to power
 *  leaves the VDPU381 cores as they are (its own device's _STA says so).
 *
 *  Afterwards, reads only: each core's function register 0 (the VDPU381
 *  version) and the status word of its two IOMMU instances (bit 0 =
 *  paging; 0, the reset state, is expected); the AV1 decoder's register 0
 *  (its ID) and its IOMMU's control word (vsi-iommu, 0 expected).
 *
 *  THIS FILE HAS NOT BEEN RUN ON HARDWARE.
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

#define ACLK_HZ     800000000U
#define CORE_HZ     600000000U
#define CABAC_HZ    600000000U
#define HEVC_CA_HZ  1000000000U
#define AV1_ACLK_HZ 400000000U

/* rk3588-base.dtsi vdec0 / vdec1: link at +0x000, function at +0x100,
 * cache at +0x600, IOMMU instances at +0x700 and +0x740. */
#define VDEC0_BASE        0xFDC38000UL
#define VDEC1_BASE        0xFDC40000UL
#define VDEC_FUNC_REG0    0x100
#define VDEC_MMU0_STATUS  (0x700 + 0x04)
#define VDEC_MMU1_STATUS  (0x740 + 0x04)

/* av1d and av1d_mmu (vsi-iommu.c: control at 0x388) */
#define AV1D_BASE         0xFDC70000UL
#define AV1D_MMU_BASE     0xFDCA0000UL
#define AV1D_MMU_CONTROL  0x388

#define POLL_TIMEOUT_US  10000

typedef struct {
  CONST CHAR8    *Name;
  UINT32         PwrBit;      /* PWR and MEM_PWR */
  UINT32         MemBit;      /* MEM_STATUS (1 = off), CHAIN_STATUS (1 = on) */
  UINT32         RepairBit;   /* REPAIR_STATUS: 1 = on */
  UINT32         IdleBit;     /* REQ / ACK / IDLE */
} VDEC_DOMAIN;

STATIC CONST VDEC_DOMAIN  mVdpu    = { "vdpu", BIT10, BIT18, BIT9, BIT8 };
STATIC CONST VDEC_DOMAIN  mRkvdec0 = { "rkvdec0", BIT8, BIT16, BIT7, BIT6 };
STATIC CONST VDEC_DOMAIN  mRkvdec1 = { "rkvdec1", BIT9, BIT17, BIT8, BIT7 };
STATIC CONST VDEC_DOMAIN  mAv1     = { "av1", BIT12, BIT20, BIT11, BIT9 };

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

/**
  Whether a setting takes its default although it is stored.  Older firmware
  stored its default, off, at the first start, so a board whose default is on
  now would stay without the feature.  The variable Marker holds the default
  the setting was last given; what the user sets after that stays.
**/
BOOLEAN
EFIAPI
SettingDefaultChanged (
  IN CHAR16  *Marker,
  IN UINT8   Default
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       From;

  Size   = sizeof (From);
  Status = gRT->GetVariable (Marker, &gRK3588DxeFormSetGuid, NULL, &Size, &From);
  if (EFI_ERROR (Status)) {
    From = 0;
  }

  if (From == Default) {
    return FALSE;
  }

  Status = gRT->SetVariable (
                  Marker,
                  &gRK3588DxeFormSetGuid,
                  EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS,
                  sizeof (Default),
                  &Default
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: %s was not stored: %r\n", Marker, Status));
  }

  return TRUE;
}

VOID
EFIAPI
SetupVdecVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  if (!FixedPcdGetBool (PcdAcpiVdecSupported)) {
    return;
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (
                  L"AcpiVdec",
                  &gRK3588DxeFormSetGuid,
                  NULL,
                  &Size,
                  &Var8
                  );
  if (SettingDefaultChanged (L"AcpiVdecDefault", FixedPcdGet8 (PcdAcpiVdecDefault)) ||
      EFI_ERROR (Status) || (Var8 > 1))
  {
    Status = PcdSet8S (PcdAcpiVdec, FixedPcdGet8 (PcdAcpiVdecDefault));
    ASSERT_EFI_ERROR (Status);
  }
}

/* The smallest divider (1..32) that brings Parent to Max or below. */
STATIC
UINT32
VdecDiv (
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
VdecPick (
  IN  UINT32  Gpll,
  IN  UINT32  Cpll,
  IN  UINT32  Max,
  OUT UINT32  *Mux,
  OUT UINT32  *DivField
  )
{
  UINT32  GDiv;
  UINT32  CDiv;

  GDiv = VdecDiv (Gpll, Max);
  CDiv = VdecDiv (Cpll, Max);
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
VdecSetClocks (
  VOID
  )
{
  UINT32  Gpll;
  UINT32  Cpll;
  UINT32  Mux;
  UINT32  Div;
  UINT32  Aclk;
  UINT32  Core;
  UINT32  Cabac;
  UINT32  Hevc;
  UINT32  V89, V90, V91, V93, V94;

  Gpll = HAL_CRU_ClkGetFreq (PLL_GPLL);
  Cpll = HAL_CRU_ClkGetFreq (PLL_CPLL);

  /* aclk_rkvdec0_root and aclk_rkvdec1_root: [8:7] mux, [6:2] div */
  Aclk = VdecPick (Gpll, Cpll, ACLK_HZ, &Mux, &Div);
  V89  = (Mux << 7) | (Div << 2);
  V93  = (Mux << 7) | (Div << 2);

  /* clk_rkvdec0_ca [5] mux [4:0] div; clk_rkvdec1_ca [14] mux [13:9] div */
  Cabac = VdecPick (Gpll, Cpll, CABAC_HZ, &Mux, &Div);
  V90   = (Mux << 5) | Div;
  V93  |= (Mux << 14) | (Div << 9);

  /* clk_rkvdec0_hevc_ca [12:11] mux [10:6] div; clk_rkvdec1_hevc_ca
   * [6:5] mux [4:0] div */
  Hevc = VdecPick (Gpll, Cpll, HEVC_CA_HZ, &Mux, &Div);
  V90 |= (Mux << 11) | (Div << 6);
  V94  = (Mux << 5) | Div;

  /* clk_rkvdec0_core [5] mux [4:0] div; clk_rkvdec1_core [12] mux [11:7] div */
  Core = VdecPick (Gpll, Cpll, CORE_HZ, &Mux, &Div);
  V91  = (Mux << 5) | Div;
  V94 |= (Mux << 12) | (Div << 7);

  MmioWrite32 (CRU_CLKSEL (89), (0x1FCU << 16) | V89);
  MmioWrite32 (CRU_CLKSEL (90), ((0x1FC0U | 0x3FU) << 16) | V90);
  MmioWrite32 (CRU_CLKSEL (91), (0x3FU << 16) | V91);
  MmioWrite32 (CRU_CLKSEL (93), ((0x7E00U | 0x1FCU) << 16) | V93);
  MmioWrite32 (CRU_CLKSEL (94), ((0x1F80U | 0x7FU) << 16) | V94);

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: VDEC: gpll %u Hz, cpll %u Hz -> aclk %u, core %u, cabac %u, hevc_cabac %u Hz\n",
    Gpll,
    Cpll,
    Aclk,
    Core,
    Cabac,
    Hevc
    ));
  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: VDEC: CLKSEL_CON89=0x%08x 90=0x%08x 91=0x%08x 93=0x%08x 94=0x%08x 98=0x%08x\n",
    MmioRead32 (CRU_CLKSEL (89)),
    MmioRead32 (CRU_CLKSEL (90)),
    MmioRead32 (CRU_CLKSEL (91)),
    MmioRead32 (CRU_CLKSEL (93)),
    MmioRead32 (CRU_CLKSEL (94)),
    MmioRead32 (CRU_CLKSEL (98))
    ));
}

/* aclk_av1_root from GPLL or CPLL (at most 400 MHz), pclk_av1_root 200 MHz. */
STATIC
VOID
VdecSetAv1Clocks (
  VOID
  )
{
  UINT32  Gpll;
  UINT32  Cpll;
  UINT32  Mux;
  UINT32  Div;
  UINT32  Aclk;

  Gpll = HAL_CRU_ClkGetFreq (PLL_GPLL);
  Cpll = HAL_CRU_ClkGetFreq (PLL_CPLL);
  Aclk = VdecPick (Gpll, Cpll, AV1_ACLK_HZ, &Mux, &Div);

  /* [6:5] aclk mux, [4:0] div, [8:7] pclk mux (0: clk_200m_src) */
  MmioWrite32 (CRU_CLKSEL (163), (0x1FFU << 16) | (Mux << 5) | Div);

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: VDEC: av1 aclk %u Hz, pclk 200 MHz; CLKSEL_CON163=0x%08x\n",
    Aclk,
    MmioRead32 (CRU_CLKSEL (163))
    ));
}

/* rockchip_pmu_set_idle_request(false). */
STATIC
BOOLEAN
VdecIdleRelease (
  IN CONST VDEC_DOMAIN  *Pd
  )
{
  MmioWrite32 (PMU_REQ, Pd->IdleBit << 16);
  if (!PollBits (PMU_ACK, Pd->IdleBit, 0) || !PollBits (PMU_IDLE, Pd->IdleBit, 0)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: VDEC: %a bus did not leave idle (ACK=0x%08x IDLE=0x%08x)\n",
      Pd->Name,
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
VdecMemReset (
  IN CONST VDEC_DOMAIN  *Pd
  )
{
  if (!PollBits (PMU_CHAIN_STATUS, Pd->MemBit, Pd->MemBit)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: %a chain status not on (0x%08x)\n", Pd->Name, MmioRead32 (PMU_CHAIN_STATUS)));
    return FALSE;
  }

  MicroSecondDelay (20);

  MmioWrite32 (PMU_MEM_PWR, (Pd->PwrBit << 16) | Pd->PwrBit);
  if (!PollBits (PMU_MEM_STATUS, Pd->MemBit, Pd->MemBit)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: %a memory did not go off (0x%08x)\n", Pd->Name, MmioRead32 (PMU_MEM_STATUS)));
    return FALSE;
  }

  MmioWrite32 (PMU_MEM_PWR, Pd->PwrBit << 16);
  if (!PollBits (PMU_MEM_STATUS, Pd->MemBit, 0)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: %a memory did not come on (0x%08x)\n", Pd->Name, MmioRead32 (PMU_MEM_STATUS)));
    return FALSE;
  }

  return TRUE;
}

STATIC
BOOLEAN
VdecDomainOn (
  IN CONST VDEC_DOMAIN  *Pd
  )
{
  BOOLEAN  MemWasOn;

  if ((MmioRead32 (PMU_REPAIR_STATUS) & Pd->RepairBit) != 0) {
    if ((MmioRead32 (PMU_IDLE) & Pd->IdleBit) == 0) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: %a was already on\n", Pd->Name));
      return TRUE;
    }

    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: %a was already on with its bus idle, releasing it\n", Pd->Name));
    return VdecIdleRelease (Pd);
  }

  MemWasOn = (MmioRead32 (PMU_MEM_STATUS) & Pd->MemBit) == 0;

  MmioWrite32 (PMU_PWR, Pd->PwrBit << 16);

  if (MemWasOn && !VdecMemReset (Pd)) {
    return FALSE;
  }

  if (!PollBits (PMU_REPAIR_STATUS, Pd->RepairBit, Pd->RepairBit)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: VDEC: %a did not come up (REPAIR=0x%08x MEM=0x%08x)\n",
      Pd->Name,
      MmioRead32 (PMU_REPAIR_STATUS),
      MmioRead32 (PMU_MEM_STATUS)
      ));
    return FALSE;
  }

  return VdecIdleRelease (Pd);
}

STATIC
VOID
VdecLogCore (
  IN UINT32  Core,
  IN UINTN   Base
  )
{
  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: VDEC: core %u version=0x%08x mmu status=0x%08x/0x%08x\n",
    Core,
    MmioRead32 (Base + VDEC_FUNC_REG0),
    MmioRead32 (Base + VDEC_MMU0_STATUS),
    MmioRead32 (Base + VDEC_MMU1_STATUS)
    ));
}

VOID
EFIAPI
VdecPowerOn (
  VOID
  )
{
  if (!FixedPcdGetBool (PcdAcpiVdecSupported) || (PcdGet8 (PcdAcpiVdec) == 0) ||
      ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_ACPI) == 0))
  {
    return;
  }

  /* 1. Clocks: the rates first, then the gates. */
  VdecSetClocks ();
  VdecSetAv1Clocks ();
  MmioWrite32 (CRU_GATE (44), (BIT0 | BIT1 | BIT2 | BIT5) << 16);
  MmioWrite32 (CRU_GATE (40), 0x3FFU << 16);
  MmioWrite32 (CRU_GATE (41), 0x1FFU << 16);
  MmioWrite32 (CRU_GATE (68), 0x3FU << 16);

  /* 2. Resets released (their reset state; the write is for certainty). */
  MmioWrite32 (CRU_SOFTRST (40), 0x3FCU << 16);
  MmioWrite32 (CRU_SOFTRST (41), 0x1FCU << 16);
  MmioWrite32 (CRU_SOFTRST (68), 0x36U << 16);

  /* 3. Domains, parent first. */
  if ((MmioRead32 (PMU_PWR_STATUS) & PD_VCODEC_PWR) != 0) {
    MmioWrite32 (PMU_PWR, PD_VCODEC_PWR << 16);
    if (!PollBits (PMU_PWR_STATUS, PD_VCODEC_PWR, 0)) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: vcodec did not come up (PWR_STATUS=0x%08x)\n", MmioRead32 (PMU_PWR_STATUS)));
      return;
    }
  } else {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: vcodec was already on\n"));
  }

  if (!VdecDomainOn (&mVdpu)) {
    return;
  }

  if (!VdecDomainOn (&mRkvdec0)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: core 0 not powered, decoder left off\n"));
    return;
  }

  VdecLogCore (0, VDEC0_BASE);

  if (VdecDomainOn (&mRkvdec1)) {
    VdecLogCore (1, VDEC1_BASE);
  } else {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: core 1 not powered; core 0 alone\n"));
  }

  if (VdecDomainOn (&mAv1)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: VDEC: av1 id=0x%08x mmu control=0x%08x\n",
      MmioRead32 (AV1D_BASE),
      MmioRead32 (AV1D_MMU_BASE + AV1D_MMU_CONTROL)
      ));
  } else {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: VDEC: av1 not powered; no AV1 decoder\n"));
  }
}
