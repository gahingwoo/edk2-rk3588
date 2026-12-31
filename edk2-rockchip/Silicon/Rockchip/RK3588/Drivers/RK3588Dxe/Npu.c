/** @file
 *
 *  Power up the RK3588 NPU (RKNN, three cores) for an OS driver that has no
 *  clock, regulator or power-domain framework (Windows, woa-rockchip-npu).
 *
 *  Runs once, at the first ReadyToBoot, only when the board sets
 *  PcdAcpiNpuSupported, "NPU (experimental)" is enabled in setup
 *  (PcdAcpiNpu) and the firmware hands the OS ACPI tables.  With any of
 *  those missing nothing in here touches the hardware, and AcpiPlatformDxe
 *  does not install the NPU's SSDT (Npu.asl) either.
 *
 *  The order is the one Linux uses: the rail, then the domains parent first,
 *  then the block.  Every step checks the previous one and stops on a
 *  failure, before any register of the NPU itself is read.
 *
 *  1. The rail, vdd_npu_s0: an RK8602 on I2C1 at 0x42 on the TaishanPi 4M
 *     (as on the ROCK 5B), driven through Rk860xRegulatorDxe; the board
 *     lists it in PcdRk860xRegulator* with the tag SCMI_CLK_NPU.  Set to
 *     800 mV, inside the 550-950 mV the device tree allows, and switched on
 *     if it is off.  Refused unless the regulator reads back a voltage
 *     inside that range first; every write is read back.  Rockchip's RK3588
 *     NPU OPP table (vendor rk3588s.dtsi npu_opp_table) asks at most 750 mV
 *     at 800 MHz and 700 mV at 700 MHz for the slowest bin, so 800 mV at the
 *     clock below leaves 50 mV or more.  The RK3576 NPU work measured wrong
 *     results at its table's voltage (750 mV, 786 MHz) and none 50 mV higher.
 *
 *  2. The clock, clk_npu_dsu0 (clk-rk3588.c "npu"): CLKSEL_CON(73) [9:7] mux
 *     (gpll cpll aupll npll spll), [6:2] div.  The fastest of GPLL / n and
 *     CPLL / n that does not exceed NPU_MAX_HZ, from the PLL rates read
 *     back: 750 MHz from a 1500 MHz CPLL.  The CRU, not SCMI: on the RK3576
 *     the SCMI/PVTPLL route was measured to complete no NPU job, and the
 *     RK3588 TF-A clock code is not in this tree to show what its SCMI NPU
 *     clock does.  The SCMI NPU rate and CLKSEL_CON(74) are logged, read
 *     only.  hclk_npu_root and pclk_npu_root keep their muxes (mainline does
 *     not assign them).  Gates (set-to-disable, hiword mask), opened:
 *       CLKGATE_CON(27) bit 0 aclk_npu1, 2 hclk_npu1
 *       CLKGATE_CON(28) bit 0 aclk_npu2, 2 hclk_npu2
 *       CLKGATE_CON(29) bit 0 hclk_npu_root, 1 clk_npu_dsu0, 4 pclk_npu_root
 *       CLKGATE_CON(30) bit 1 hclk_npu_cm0_root, 6 aclk_npu0, 8 hclk_npu0
 *     hclk_npu_cm0_root is in PD_NPUTOP's clock list; the rest are the
 *     clocks of the rknn_core nodes and their domains.
 *
 *  3. The resets (rst-rk3588.c), released: SOFTRST_CON(27) and (28) bits
 *     0-3 (A/H_RKNN1/2 and their BIUs), SOFTRST_CON(29) bits 3, 5
 *     (A_RKNN_DSU0, P_NPUTOP_BIU), SOFTRST_CON(30) bits 6-9 (A/H_RKNN0 and
 *     their BIUs).  Released is their reset state; the write is for
 *     certainty.
 *
 *  4. The domains (pm-domains.c rk3588_pm_domains[] and rk3588_pmu):
 *       PD_NPU    PWR_CON (0x14C) bit 1, on when PWR_STATUS (0x180) bit 1
 *                 is 0; no bus idle, need_regulator
 *       PD_NPUTOP pwr bit 3, mem status bit 11, repair (0x290) bit 2,
 *                 idle req/ack/idle bit 1
 *       PD_NPU1   pwr bit 4, mem status bit 12, repair bit 3, idle bit 2
 *       PD_NPU2   pwr bit 5, mem status bit 13, repair bit 4, idle bit 3
 *     Each in rockchip_pd_power()'s order: power on (with the memory chain
 *     reset of rockchip_pmu_domain_mem_reset() when the domain's memory was
 *     already on), wait for the repair status, release the bus idle
 *     request, wait for ack and idle to clear.  The RK3588 domains have no
 *     PMU clock ungate.  Linux restores the domain's QoS registers next;
 *     nothing here touches a QoS register.  A domain already on is left as
 *     it is, apart from releasing a bus idle request that is still set.
 *
 *  5. 1 GHz, on a board that sets PcdAcpiNpuClockSupported and with "NPU
 *     Clock" at 1 GHz (PcdAcpiNpuClock).  No PLL divides to 1 GHz; Linux
 *     gets it from the NPU's PVTPLL, a ring oscillator in the NPU GRF whose
 *     speed follows the rail (TF-A rk3588_clk.c clk_npu_set_rate()).  The
 *     vendor OPP table asks 850 mV at 1 GHz for the slowest bin, which is
 *     also its maximum; the bin is not read here, so every chip gets
 *     850 mV.  RK3588J, RK3588M and the "B" parts have no 1 GHz OPP (950 MHz
 *     at most) and stay at 750 MHz, as does a chip whose OTP does not read.
 *     Order: the rail up and read back, then the ring started with TF-A's
 *     values and its frequency counter checked.  Any failure puts the rail
 *     back to 800 mV and leaves the ring off.
 *
 *     The counter is NPU GRF + 0x50: the vendor kernel measures the NPU's
 *     PVTPLL there (rk3588s.dtsi npu_opp_table, rockchip,pvtm-offset =
 *     <0x50>, with rockchip,grf = <&npu_grf>), in MHz.  It is not + 0x24,
 *     which TF-A's clk_scmi_npu_get_rate() reads: the TRM (part 1, NPU_GRF)
 *     has NPU_GRF_NPUTOP_CON there, and it read 0 on the TaishanPi 4M with
 *     the ring started.  The TRM does not list + 0x50.  If it shows nothing
 *     while the NPU is on its own clock, it is read once more with the idle
 *     NPU on the ring for about 2 ms, which is how the vendor kernel and
 *     TF-A use it.  Every raw value goes to the debug log.
 *
 *     Apart from that one check this file does not move the NPU onto the
 *     ring: it is handed over on clk_npu_dsu0 at 750 MHz.  A driver that asks (Npu.asl, _DSM function 2) finds the ring
 *     running, which is the proof that the rail is at 850 mV, and may then
 *     switch CLKSEL_CON(74) bit 0 itself while jobs run and back when the
 *     NPU is idle or hot.  It needs no regulator for that: the rail stays
 *     where it is, and I2C1 belongs to the OS.  A driver that does not ask
 *     runs at 750 MHz as before.
 *
 *  Afterwards, reads only: each core's PC version registers and the status
 *  word of its IOMMU instances (bit 0 = paging enabled; it should be 0, the
 *  reset state, so the NPU's DMA goes through untranslated).
 *
 *  Steps 1 to 4 run on the TaishanPi 4M.  Step 5 has
 *  run there only with the wrong counter, which refused the ring; WITH + 0x50
 *  IT HAS NOT BEEN RUN ON HARDWARE.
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
#include <Library/OtpLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/ArmScmi.h>
#include <Protocol/ArmScmiClockProtocol.h>
#include <Protocol/I2c.h>
#include <Protocol/Rk860xRegulator.h>
#include <Soc.h>
#include <VarStoreData.h>

#include "RK3588DxeFormSetGuid.h"
#include "Npu.h"

#define SCMI_CLK_NPU  6

/* rk3588_pmu in pm-domains.c, PMU at 0xfd8d8000. */
#define PMU_PWR             (SYS_PMU_BASE + 0x14C)
#define PMU_PWR_STATUS      (SYS_PMU_BASE + 0x180)
#define PMU_REQ             (SYS_PMU_BASE + 0x10C)
#define PMU_ACK             (SYS_PMU_BASE + 0x118)
#define PMU_IDLE            (SYS_PMU_BASE + 0x120)
#define PMU_MEM_PWR         (SYS_PMU_BASE + 0x1A0)
#define PMU_CHAIN_STATUS    (SYS_PMU_BASE + 0x1F0)
#define PMU_MEM_STATUS      (SYS_PMU_BASE + 0x1F8)
#define PMU_REPAIR_STATUS   (SYS_PMU_BASE + 0x290)

#define PD_NPU_PWR          BIT1             /* PWR and PWR_STATUS (1 = off) */

#define CRU_CLKSEL(n)       (CRU_BASE + 0x300 + (n) * 4)
#define CRU_GATE(n)         (CRU_BASE + 0x800 + (n) * 4)
#define CRU_SOFTRST(n)      (CRU_BASE + 0xA00 + (n) * 4)

#define DSU0_SEL_MASK       0x3FCU           /* CLKSEL_CON(73) [9:2] */
#define DSU0_DIV_SHIFT      2
#define DSU0_MUX_SHIFT      7
#define DSU0_MUX_GPLL       0
#define DSU0_MUX_CPLL       1
#define NPU_MAX_HZ          800000000U

/* The three cores (rk3588-base.dtsi rknn_core_0..2, rknn_mmu_0..2). */
#define NPU_BASE            0xFDAB0000UL
#define NPU_CORE_STRIDE     0x10000UL
#define NPU_PC_VERSION      0x0000
#define NPU_PC_VERSION_NUM  0x0004
#define RK_MMU_STATUS       0x04

/* vdd_npu_s0: 800 mV, inside the device tree's 550-950 mV. */
#define NPU_RAIL_UV         800000U
#define NPU_RAIL_MIN_UV     550000U
#define NPU_RAIL_MAX_UV     950000U

/* npu_opp_table, opp-1000000000: 850 mV for the slowest bin, and the maximum. */
#define NPU_RAIL_1GHZ_UV    850000U

/* The NPU GRF's PVTPLL registers and values, TF-A rk3588_clk.c. */
#define NPU_GRF_BASE        0xFD5A2000UL
#define NPU_PVTPLL_CON0_L   (NPU_GRF_BASE + 0x0C)
#define NPU_PVTPLL_CON0_H   (NPU_GRF_BASE + 0x10)
#define NPU_PVTPLL_CON1     (NPU_GRF_BASE + 0x14)
#define NPU_PVTPLL_CON2     (NPU_GRF_BASE + 0x18)
#define NPU_PVTPLL_COUNT    (NPU_GRF_BASE + 0x50)   /* vendor rockchip,pvtm-offset, MHz */
#define NPU_PVTPLL_MHZ_MASK 0x3FFFU
#define NPU_PVTPLL_SETTLE_US 1100U          /* the vendor kernel's wait before it reads */
#define NPU_PVTPLL_SAMPLES  4U
#define NPU_PVTPLL_RING     1U              /* 1 GHz: ring 1, length 12 */
#define NPU_PVTPLL_LENGTH   12U
/* The counter must show more than the 750 MHz it replaces, and a sane value. */
#define NPU_PVTPLL_MIN_MHZ  800U
#define NPU_PVTPLL_MAX_MHZ  1300U

/* OTP (vendor rk3588s.dtsi and rknpu_devfreq.c rk3588_npu_get_soc_info) */
#define OTP_CPU_CODE        0x02
#define OTP_SPEC_SERIAL     0x06            /* bits [4:0]: 0xd RK3588M, 0xa RK3588J */
#define OTP_CUSTOMER_DEMAND 0x22            /* bits [7:4]: 3 = the "B" OPP table */

#define POLL_TIMEOUT_US     10000

typedef struct {
  CONST CHAR8    *Name;
  UINT32         PwrBit;      /* PWR and MEM_PWR */
  UINT32         MemBit;      /* MEM_STATUS (1 = off), CHAIN_STATUS (1 = on) */
  UINT32         RepairBit;   /* REPAIR_STATUS: 1 = on */
  UINT32         IdleBit;     /* REQ / ACK / IDLE */
} NPU_DOMAIN;

STATIC CONST NPU_DOMAIN  mNpuDomains[] = {
  { "nputop", BIT3, BIT11, BIT2, BIT1 },
  { "npu1",   BIT4, BIT12, BIT3, BIT2 },
  { "npu2",   BIT5, BIT13, BIT4, BIT3 },
};

/* For OsHandover.c: what NpuPowerOn () found before its first write. */
STATIC RK860X_REGULATOR_PROTOCOL  *mRail;      /* set once the rail was read */
STATIC UINT32                     mRailUvBefore;
STATIC BOOLEAN                    mRailOnBefore;
STATIC BOOLEAN                    mTopOnBefore;
STATIC BOOLEAN                    mRingTouched;
STATIC UINT32                     mRingBefore[4];  /* CON0_L, CON0_H, CON1, CON2 */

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
SetupNpuVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  if (!FixedPcdGetBool (PcdAcpiNpuSupported)) {
    return;
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (
                  L"AcpiNpu",
                  &gRK3588DxeFormSetGuid,
                  NULL,
                  &Size,
                  &Var8
                  );
  if (EFI_ERROR (Status) || (Var8 > 1)) {
    Status = PcdSet8S (PcdAcpiNpu, FixedPcdGet8 (PcdAcpiNpuDefault));
    ASSERT_EFI_ERROR (Status);
  }

  if (!FixedPcdGetBool (PcdAcpiNpuClockSupported)) {
    return;
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (
                  L"AcpiNpuClock",
                  &gRK3588DxeFormSetGuid,
                  NULL,
                  &Size,
                  &Var8
                  );
  if (EFI_ERROR (Status) || (Var8 > ACPI_NPU_CLOCK_1000MHZ)) {
    Status = PcdSet8S (PcdAcpiNpuClock, FixedPcdGet8 (PcdAcpiNpuClockDefault));
    ASSERT_EFI_ERROR (Status);
  }
}

/*
 * vdd_npu_s0 to 800 mV and on.  Refuses, and the caller then powers
 * nothing, unless exactly the expected regulator answers with a voltage
 * inside the device tree's range.
 */
STATIC
BOOLEAN
NpuRailOn (
  OUT RK860X_REGULATOR_PROTOCOL  **Rail
  )
{
  EFI_STATUS                 Status;
  EFI_HANDLE                 *Handles;
  UINTN                      Count;
  UINTN                      Index;
  RK860X_REGULATOR_PROTOCOL  *Reg;
  RK860X_REGULATOR_PROTOCOL  *Found;
  UINT32                     Uv;
  BOOLEAN                    Enabled;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gRk860xRegulatorProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: no RK860x regulator at all (%r)\n", Status));
    return FALSE;
  }

  Found = NULL;
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gRk860xRegulatorProtocolGuid, (VOID **)&Reg);
    if (!EFI_ERROR (Status) && (Reg->Tag == SCMI_CLK_NPU)) {
      Found = Reg;
      break;
    }
  }

  gBS->FreePool (Handles);

  if (Found == NULL) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: no RK860x regulator tagged for the NPU\n"));
    return FALSE;
  }

  Reg = Found;
  if (EFI_ERROR (Reg->GetVoltage (Reg, &Uv, FALSE)) ||
      EFI_ERROR (Reg->GetEnable (Reg, &Enabled, FALSE)))
  {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 could not be read\n"));
    return FALSE;
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU: vdd_npu_s0 (I2C%u 0x%02x) found at %u uV, %a\n",
    (UINT32)I2C_DEVICE_BUS (Reg->Identifier),
    (UINT32)I2C_DEVICE_ADDRESS (Reg->Identifier),
    Uv,
    Enabled ? "on" : "off"
    ));

  /*
   * A rail that is on at a voltage outside the device tree's range is not
   * ours to change. A rail that is off can be at anything; nothing sees
   * that voltage until it is switched on, and the 800 mV written below
   * must read back before it is.
   *
   * "On" is BUCK_EN (bit 7) of VSEL0_A, the enable register Linux's
   * fan53555 driver uses for an RK8602 with fcs,suspend-voltage-selector
   * = <1>; with the EN pin high, that bit switches the buck. Linux leaves
   * it clear (VSEL0_A = 0x17) once it has turned the unused rail off, and
   * the chip keeps that across a reboot, so "off" here after Linux is
   * expected and SetEnable below is what Linux's regulator_enable() does.
   */
  if (Enabled && ((Uv < NPU_RAIL_MIN_UV) || (Uv > NPU_RAIL_MAX_UV))) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 on and outside 550-950 mV, not touching it\n"));
    return FALSE;
  }

  mRail         = Reg;
  mRailUvBefore = Uv;
  mRailOnBefore = Enabled;

  if (Uv != NPU_RAIL_UV) {
    if (EFI_ERROR (Reg->SetVoltage (Reg, NPU_RAIL_UV, FALSE)) ||
        EFI_ERROR (Reg->GetVoltage (Reg, &Uv, FALSE)) ||
        (Uv != NPU_RAIL_UV))
    {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 did not take 800 mV (reads %u uV)\n", Uv));
      return FALSE;
    }
  }

  if (!Enabled) {
    if (EFI_ERROR (Reg->SetEnable (Reg, TRUE, FALSE)) ||
        EFI_ERROR (Reg->GetEnable (Reg, &Enabled, FALSE)) ||
        !Enabled)
    {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 did not switch on\n"));
      return FALSE;
    }
  }

  /*
   * regulator-enable-ramp-delay = <500> (us) and regulator-ramp-delay =
   * <2300> (uV/us): 500 us + 174 us at most for 550 -> 950 mV.
   */
  MicroSecondDelay (1000);

  DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 %u uV, on\n", Uv));
  *Rail = Reg;
  return TRUE;
}

/* Whether the chip's OPP table has 1 GHz at all. */
STATIC
BOOLEAN
NpuChipHas1GHz (
  VOID
  )
{
  UINT8  Code[2];
  UINT8  Serial;
  UINT8  Demand;

  OtpRead (OTP_CPU_CODE, sizeof (Code), Code);
  OtpRead (OTP_SPEC_SERIAL, 1, &Serial);
  OtpRead (OTP_CUSTOMER_DEMAND, 1, &Demand);
  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU: OTP chip %02x%02x, serial spec 0x%02x, customer demand 0x%02x\n",
    Code[0],
    Code[1],
    Serial,
    Demand
    ));

  if ((Code[0] != 0x35) || (Code[1] != 0x88)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: OTP does not name an RK3588, staying at 750 MHz\n"));
    return FALSE;
  }

  Serial &= 0x1F;
  if ((Serial == 0xD) || (Serial == 0xA) || ((Demand >> 4) == 0x3)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: this RK3588 variant has no 1 GHz NPU OPP, staying at 750 MHz\n"));
    return FALSE;
  }

  return TRUE;
}

/* The ring off.  The NPU must not be running from it. */
STATIC
VOID
NpuRingOff (
  VOID
  )
{
  MmioWrite32 (NPU_PVTPLL_CON0_L, 0x00030000);
}

/* Read only: what TF-A's SCMI NPU clock reports, for the log. */
STATIC
VOID
NpuLogScmiRate (
  VOID
  )
{
  EFI_STATUS           Status;
  SCMI_CLOCK_PROTOCOL  *Clock;
  EFI_GUID             ClockGuid = ARM_SCMI_CLOCK_PROTOCOL_GUID;
  UINT64               Rate;

  Status = gBS->LocateProtocol (&ClockGuid, NULL, (VOID **)&Clock);
  if (!EFI_ERROR (Status)) {
    Status = Clock->RateGet (Clock, SCMI_CLK_NPU, &Rate);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: SCMI NPU rate not readable (%r)\n", Status));
    return;
  }

  DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: SCMI NPU clock reports %lu Hz (not used)\n", Rate));
}

/*
 * Every register the ring depends on, raw.  The NPU GRF's must be clocked
 * (CON29 bit 13).  None of the NPU cores' registers is read here.
 */
STATIC
VOID
NpuRingDump (
  IN CONST CHAR8  *When
  )
{
  UINTN  Offset;

  DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: ring dump, %a\n", When));
  for (Offset = 0; Offset < 0x60; Offset += 0x10) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: NPU:  GRF+0x%02x: %08x %08x %08x %08x\n",
      (UINT32)Offset,
      MmioRead32 (NPU_GRF_BASE + Offset),
      MmioRead32 (NPU_GRF_BASE + Offset + 0x4),
      MmioRead32 (NPU_GRF_BASE + Offset + 0x8),
      MmioRead32 (NPU_GRF_BASE + Offset + 0xC)
      ));
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU:  CLKSEL73-74: %08x %08x  GATE27-30: %08x %08x %08x %08x\n",
    MmioRead32 (CRU_CLKSEL (73)),
    MmioRead32 (CRU_CLKSEL (74)),
    MmioRead32 (CRU_GATE (27)),
    MmioRead32 (CRU_GATE (28)),
    MmioRead32 (CRU_GATE (29)),
    MmioRead32 (CRU_GATE (30))
    ));
  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU:  SOFTRST27-30: %08x %08x %08x %08x  PWR_STATUS=%08x REPAIR=%08x IDLE=%08x\n",
    MmioRead32 (CRU_SOFTRST (27)),
    MmioRead32 (CRU_SOFTRST (28)),
    MmioRead32 (CRU_SOFTRST (29)),
    MmioRead32 (CRU_SOFTRST (30)),
    MmioRead32 (PMU_PWR_STATUS),
    MmioRead32 (PMU_REPAIR_STATUS),
    MmioRead32 (PMU_IDLE)
    ));
}

/*
 * The ring's rate, after its counter has settled.  Every sample must be in
 * range; the last one is returned in Mhz either way.
 */
STATIC
BOOLEAN
NpuRingCount (
  IN  CONST CHAR8  *When,
  OUT UINT32       *Mhz
  )
{
  UINT32   Raw[NPU_PVTPLL_SAMPLES];
  UINTN    Index;
  BOOLEAN  Good;

  Good = TRUE;
  for (Index = 0; Index < NPU_PVTPLL_SAMPLES; Index++) {
    MicroSecondDelay ((Index == 0) ? NPU_PVTPLL_SETTLE_US : 100);
    Raw[Index] = MmioRead32 (NPU_PVTPLL_COUNT);
    *Mhz       = Raw[Index] & NPU_PVTPLL_MHZ_MASK;
    if ((*Mhz < NPU_PVTPLL_MIN_MHZ) || (*Mhz > NPU_PVTPLL_MAX_MHZ)) {
      Good = FALSE;
    }
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU: ring count, %a: GRF+0x50 = %08x %08x %08x %08x (%a)\n",
    When,
    Raw[0],
    Raw[1],
    Raw[2],
    Raw[3],
    Good ? "good" : "not 800-1300 MHz"
    ));
  return Good;
}

/*
 * Rail to 850 mV, then the 1 GHz ring running beside the NPU's own clock
 * (step 5 above).  On any failure: ring off, rail back to 800 mV.
 */
STATIC
VOID
NpuPrepare1GHz (
  IN RK860X_REGULATOR_PROTOCOL  *Rail
  )
{
  UINT32   Uv;
  UINT32   Mhz;
  BOOLEAN  Good;

  /* PCLK_NPU_GRF and its reset (CON29 bit 13), for the ring's registers. */
  MmioWrite32 (CRU_GATE (29), BIT13 << 16);
  MmioWrite32 (CRU_SOFTRST (29), BIT13 << 16);
  MicroSecondDelay (10);
  mRingBefore[0] = MmioRead32 (NPU_PVTPLL_CON0_L);
  mRingBefore[1] = MmioRead32 (NPU_PVTPLL_CON0_H);
  mRingBefore[2] = MmioRead32 (NPU_PVTPLL_CON1);
  mRingBefore[3] = MmioRead32 (NPU_PVTPLL_CON2);
  mRingTouched   = TRUE;
  NpuRingOff ();

  if (!FixedPcdGetBool (PcdAcpiNpuClockSupported) ||
      (PcdGet8 (PcdAcpiNpuClock) != ACPI_NPU_CLOCK_1000MHZ) ||
      !NpuChipHas1GHz ())
  {
    return;
  }

  Uv = 0;
  if (EFI_ERROR (Rail->SetVoltage (Rail, NPU_RAIL_1GHZ_UV, FALSE)) ||
      EFI_ERROR (Rail->GetVoltage (Rail, &Uv, FALSE)) ||
      (Uv != NPU_RAIL_1GHZ_UV))
  {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 did not take 850 mV (reads %u uV), staying at 750 MHz\n", Uv));
    goto Undo;
  }

  MicroSecondDelay (1000);
  DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 raised to %u uV for the 1 GHz ring\n", Uv));

  /*
   * clk_npu_pvtpll's gate and reset (CON30 bit 0), and 24 MHz as the
   * counter's reference (CLKSEL_CON74 bit 4).  All three are the reset
   * state; the writes are for certainty.
   */
  MmioWrite32 (CRU_GATE (30), BIT0 << 16);
  MmioWrite32 (CRU_SOFTRST (30), BIT0 << 16);
  MmioWrite32 (CRU_CLKSEL (74), (BIT4 << 16) | BIT4);
  NpuRingDump ("before the start");

  MmioWrite32 (NPU_PVTPLL_CON2, 0x00040000);                              /* clock gating interval */
  MmioWrite32 (NPU_PVTPLL_CON0_L, 0x07000000 | (NPU_PVTPLL_RING << 8));
  MmioWrite32 (NPU_PVTPLL_CON0_H, 0x003F0000 | NPU_PVTPLL_LENGTH);
  MmioWrite32 (NPU_PVTPLL_CON1, 0x18);                                    /* count over 24 cycles of 24 MHz: MHz */
  MmioWrite32 (NPU_PVTPLL_CON0_L, 0x00020002);                            /* ring on */
  MmioWrite32 (NPU_PVTPLL_CON0_L, 0x00010001);                            /* counter on */

  Good = NpuRingCount ("NPU on its own clock", &Mhz);
  NpuRingDump ("ring started");
  if (!Good) {
    /*
     * Once more with the NPU, which is idle, on the ring.  Its cores'
     * registers are not touched until it is back on clk_npu_dsu0.
     */
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: trying the idle NPU on the ring\n"));
    MmioWrite32 (CRU_CLKSEL (74), (BIT0 << 16) | BIT0);
    Good = NpuRingCount ("NPU on the ring", &Mhz);
    NpuRingDump ("NPU on the ring");
    NpuLogScmiRate ();
    MmioWrite32 (CRU_CLKSEL (74), BIT0 << 16);
    MicroSecondDelay (10);
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: back on clk_npu_dsu0, CLKSEL_CON74=0x%08x\n", MmioRead32 (CRU_CLKSEL (74))));
  }

  if (!Good) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: the 1 GHz ring counts %u MHz, staying at 750 MHz\n", Mhz));
    goto Undo;
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU: vdd_npu_s0 %u uV, 1 GHz ring ready at %u MHz for the driver; clk_npu_dsu0 stays as set above\n",
    Uv,
    Mhz
    ));
  return;

Undo:
  NpuRingOff ();
  if (EFI_ERROR (Rail->SetVoltage (Rail, NPU_RAIL_UV, FALSE)) ||
      EFI_ERROR (Rail->GetVoltage (Rail, &Uv, FALSE)) ||
      (Uv != NPU_RAIL_UV))
  {
    /* Never below what 750 MHz needs: SetVoltage only ever wrote 850 or 800. */
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 not confirmed back at 800 mV (reads %u uV)\n", Uv));
    return;
  }

  DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: ring off, vdd_npu_s0 back at %u uV\n", Uv));
}

/* The smallest divider (1..32) that brings Parent to Max or below. */
STATIC
UINT32
NpuDiv (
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

STATIC
VOID
NpuSetClock (
  VOID
  )
{
  UINT32  Gpll;
  UINT32  Cpll;
  UINT32  GDiv;
  UINT32  CDiv;
  UINT32  Mux;
  UINT32  Div;
  UINT32  Hz;

  Gpll = HAL_CRU_ClkGetFreq (PLL_GPLL);
  Cpll = HAL_CRU_ClkGetFreq (PLL_CPLL);
  GDiv = NpuDiv (Gpll, NPU_MAX_HZ);
  CDiv = NpuDiv (Cpll, NPU_MAX_HZ);

  if ((Cpll / CDiv) > (Gpll / GDiv)) {
    Mux = DSU0_MUX_CPLL;
    Div = CDiv;
    Hz  = Cpll / CDiv;
  } else {
    Mux = DSU0_MUX_GPLL;
    Div = GDiv;
    Hz  = Gpll / GDiv;
  }

  MmioWrite32 (
    CRU_CLKSEL (73),
    (DSU0_SEL_MASK << 16) | (Mux << DSU0_MUX_SHIFT) | ((Div - 1) << DSU0_DIV_SHIFT)
    );
  /* and the NPU on it, not on the PVTPLL (TF-A NPU_CLK_PATH_NOR_PLL) */
  MmioWrite32 (CRU_CLKSEL (74), BIT0 << 16);

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU: gpll %u Hz, cpll %u Hz -> clk_npu_dsu0 %a / %u = %u Hz (CLKSEL_CON73=0x%08x CON74=0x%08x)\n",
    Gpll,
    Cpll,
    (Mux == DSU0_MUX_CPLL) ? "cpll" : "gpll",
    Div,
    Hz,
    MmioRead32 (CRU_CLKSEL (73)),
    MmioRead32 (CRU_CLKSEL (74))
    ));
}

/* rockchip_pmu_set_idle_request(false). */
STATIC
BOOLEAN
NpuIdleRelease (
  IN CONST NPU_DOMAIN  *Pd
  )
{
  MmioWrite32 (PMU_REQ, Pd->IdleBit << 16);
  if (!PollBits (PMU_ACK, Pd->IdleBit, 0) || !PollBits (PMU_IDLE, Pd->IdleBit, 0)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: NPU: %a bus did not leave idle (ACK=0x%08x IDLE=0x%08x)\n",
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
NpuMemReset (
  IN CONST NPU_DOMAIN  *Pd
  )
{
  if (!PollBits (PMU_CHAIN_STATUS, Pd->MemBit, Pd->MemBit)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: %a chain status not on (0x%08x)\n", Pd->Name, MmioRead32 (PMU_CHAIN_STATUS)));
    return FALSE;
  }

  MicroSecondDelay (20);

  MmioWrite32 (PMU_MEM_PWR, (Pd->PwrBit << 16) | Pd->PwrBit);
  if (!PollBits (PMU_MEM_STATUS, Pd->MemBit, Pd->MemBit)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: %a memory did not go off (0x%08x)\n", Pd->Name, MmioRead32 (PMU_MEM_STATUS)));
    return FALSE;
  }

  MmioWrite32 (PMU_MEM_PWR, Pd->PwrBit << 16);
  if (!PollBits (PMU_MEM_STATUS, Pd->MemBit, 0)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: %a memory did not come on (0x%08x)\n", Pd->Name, MmioRead32 (PMU_MEM_STATUS)));
    return FALSE;
  }

  return TRUE;
}

STATIC
BOOLEAN
NpuDomainOn (
  IN CONST NPU_DOMAIN  *Pd
  )
{
  BOOLEAN  MemWasOn;

  if ((MmioRead32 (PMU_REPAIR_STATUS) & Pd->RepairBit) != 0) {
    if ((MmioRead32 (PMU_IDLE) & Pd->IdleBit) == 0) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: %a was already on\n", Pd->Name));
      return TRUE;
    }

    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: %a was already on with its bus idle, releasing it\n", Pd->Name));
    return NpuIdleRelease (Pd);
  }

  MemWasOn = (MmioRead32 (PMU_MEM_STATUS) & Pd->MemBit) == 0;

  MmioWrite32 (PMU_PWR, Pd->PwrBit << 16);

  if (MemWasOn && !NpuMemReset (Pd)) {
    return FALSE;
  }

  if (!PollBits (PMU_REPAIR_STATUS, Pd->RepairBit, Pd->RepairBit)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: NPU: %a did not come up (REPAIR=0x%08x MEM=0x%08x)\n",
      Pd->Name,
      MmioRead32 (PMU_REPAIR_STATUS),
      MmioRead32 (PMU_MEM_STATUS)
      ));
    return FALSE;
  }

  return NpuIdleRelease (Pd);
}

STATIC
VOID
NpuLogCores (
  VOID
  )
{
  UINTN  Core;
  UINTN  Base;

  for (Core = 0; Core < 3; Core++) {
    Base = NPU_BASE + Core * NPU_CORE_STRIDE;
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: NPU: core %u version=0x%08x version_num=0x%08x mmu status=0x%08x",
      (UINT32)Core,
      MmioRead32 (Base + NPU_PC_VERSION),
      MmioRead32 (Base + NPU_PC_VERSION_NUM),
      MmioRead32 (Base + 0xA000 + RK_MMU_STATUS)
      ));
    if (Core == 0) {
      DEBUG ((DEBUG_ERROR, "/0x%08x", MmioRead32 (Base + 0x9000 + RK_MMU_STATUS)));
    }

    DEBUG ((DEBUG_ERROR, "\n"));
  }
}

VOID
EFIAPI
NpuPowerOn (
  VOID
  )
{
  UINTN                      Index;
  RK860X_REGULATOR_PROTOCOL  *Rail;

  if (!FixedPcdGetBool (PcdAcpiNpuSupported) || (PcdGet8 (PcdAcpiNpu) == 0) ||
      ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_ACPI) == 0))
  {
    return;
  }

  /* 1. The rail.  Nothing else is touched unless it is confirmed. */
  if (!NpuRailOn (&Rail)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: rail not confirmed, NPU left off\n"));
    return;
  }

  /* 2. Clock: the rate first, then the gates. */
  NpuSetClock ();
  MmioWrite32 (CRU_GATE (27), (BIT0 | BIT2) << 16);
  MmioWrite32 (CRU_GATE (28), (BIT0 | BIT2) << 16);
  MmioWrite32 (CRU_GATE (29), (BIT0 | BIT1 | BIT4) << 16);
  MmioWrite32 (CRU_GATE (30), (BIT1 | BIT6 | BIT8) << 16);

  /* 3. Resets released. */
  MmioWrite32 (CRU_SOFTRST (27), (BIT0 | BIT1 | BIT2 | BIT3) << 16);
  MmioWrite32 (CRU_SOFTRST (28), (BIT0 | BIT1 | BIT2 | BIT3) << 16);
  MmioWrite32 (CRU_SOFTRST (29), (BIT3 | BIT5) << 16);
  MmioWrite32 (CRU_SOFTRST (30), (BIT6 | BIT7 | BIT8 | BIT9) << 16);

  /* 4. Domains, parent first. */
  mTopOnBefore = (MmioRead32 (PMU_REPAIR_STATUS) & mNpuDomains[0].RepairBit) != 0;
  if ((MmioRead32 (PMU_PWR_STATUS) & PD_NPU_PWR) != 0) {
    MmioWrite32 (PMU_PWR, PD_NPU_PWR << 16);
    if (!PollBits (PMU_PWR_STATUS, PD_NPU_PWR, 0)) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: npu did not come up (PWR_STATUS=0x%08x)\n", MmioRead32 (PMU_PWR_STATUS)));
      return;
    }
  } else {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: npu was already on\n"));
  }

  for (Index = 0; Index < ARRAY_SIZE (mNpuDomains); Index++) {
    if (!NpuDomainOn (&mNpuDomains[Index])) {
      return;
    }
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: NPU: powered, PWR_STATUS=0x%08x REPAIR=0x%08x IDLE=0x%08x MEM=0x%08x\n",
    MmioRead32 (PMU_PWR_STATUS),
    MmioRead32 (PMU_REPAIR_STATUS),
    MmioRead32 (PMU_IDLE),
    MmioRead32 (PMU_MEM_STATUS)
    ));

  NpuLogScmiRate ();

  /* 5. The domains are on, so the NPU GRF may be touched. */
  NpuPrepare1GHz (Rail);

  /* Safe to touch the block only now.  Reads only. */
  NpuLogCores ();
}

/*
 * OsHandover.c, with the NPU's domains and clocks still on: the ring as it
 * was, or off if its registers did not hold anything, with PD_NPUTOP off.
 */
VOID
EFIAPI
NpuRestoreRing (
  VOID
  )
{
  if (!mRingTouched) {
    return;
  }

  /* the NPU on clk_npu_dsu0, off a ring that is about to change */
  MmioWrite32 (CRU_CLKSEL (74), BIT0 << 16);
  if (!mTopOnBefore) {
    NpuRingOff ();
    return;
  }

  MmioWrite32 (NPU_PVTPLL_CON2, mRingBefore[3]);
  MmioWrite32 (NPU_PVTPLL_CON1, mRingBefore[2]);
  MmioWrite32 (NPU_PVTPLL_CON0_H, 0xFFFF0000U | mRingBefore[1]);
  MmioWrite32 (NPU_PVTPLL_CON0_L, 0xFFFF0000U | mRingBefore[0]);
}

/*
 * OsHandover.c: vdd_npu_s0 as NpuRailOn () found it.  A higher voltage goes
 * back before the clocks do (Final FALSE), a lower one and "off" after the
 * domains and the clocks (Final TRUE).
 */
VOID
EFIAPI
NpuRestoreRail (
  IN BOOLEAN  Final
  )
{
  UINT32   Uv;
  BOOLEAN  Enabled;

  if (mRail == NULL) {
    return;
  }

  if (EFI_ERROR (mRail->GetVoltage (mRail, &Uv, FALSE)) ||
      EFI_ERROR (mRail->GetEnable (mRail, &Enabled, FALSE)))
  {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 could not be read, left as it is\n"));
    return;
  }

  if (!Final) {
    if (mRailOnBefore && (mRailUvBefore > Uv)) {
      mRail->SetVoltage (mRail, mRailUvBefore, FALSE);
      MicroSecondDelay (1000);
    }

    return;
  }

  if (!mRailOnBefore && Enabled) {
    if ((MmioRead32 (PMU_REPAIR_STATUS) &
         (mNpuDomains[0].RepairBit | mNpuDomains[1].RepairBit | mNpuDomains[2].RepairBit)) != 0)
    {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: a domain is still on, vdd_npu_s0 stays on\n"));
      return;
    }

    if (EFI_ERROR (mRail->SetEnable (mRail, FALSE, FALSE))) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: NPU: vdd_npu_s0 did not switch off\n"));
      return;
    }
  }

  if (Uv != mRailUvBefore) {
    mRail->SetVoltage (mRail, mRailUvBefore, FALSE);
  }

  if (!EFI_ERROR (mRail->GetVoltage (mRail, &Uv, FALSE)) &&
      !EFI_ERROR (mRail->GetEnable (mRail, &Enabled, FALSE)))
  {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: handover: vdd_npu_s0 %u uV %a, was %u uV %a\n",
      Uv,
      Enabled ? "on" : "off",
      mRailUvBefore,
      mRailOnBefore ? "on" : "off"
      ));
  }
}
