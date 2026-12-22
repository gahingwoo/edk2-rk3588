/** @file
 *
 *  RK3588 TSADC: hardware thermal shutdown (TSHUT) and sampling for the
 *  ACPI thermal zones.
 *
 *  Nothing else starts the TSADC when the OS has no driver for it (Windows,
 *  ACPI mode): TF-A routes the TSADC's shutdown to a global reset, but the
 *  TSADC itself stays in its reset state, so there is no over-temperature
 *  protection at all.  Linux's rockchip_thermal resets the controller at
 *  probe and programs its own, so this changes nothing there.
 *
 *  Register layout, values and sequence: mainline
 *  drivers/thermal/rockchip_thermal.c, rk3588_tsadc_data
 *  (rk_tsadcv8_initialize, rk_tsadcv4_control, rk_tsadcv4_get_temp,
 *  rk_tsadcv3_tshut_temp, rk_tsadcv4_tshut_mode, rk3588_code_table) and
 *  rockchip_thermal_probe ().  Seven channels: 0 top, 1 big core 0,
 *  2 big core 1, 3 little core, 4 center, 5 GPU, 6 NPU.  No Q_SEL on this
 *  version (rk_tsadcv4_control only sets AUTO_EN) and no trim.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#include "RK3588DxeFormSetGuid.h"
#include "Tsadc.h"

#define TSADC_BASE                   0xFEC00000

#define TSADC_AUTO_CON               (TSADC_BASE + 0x0004)  /* TSADCV2_AUTO_CON */
#define  AUTO_EN                     BIT0                   /* TSADCV2_AUTO_EN */
#define  AUTO_EN_MASK                BIT16
#define  TSHUT_POLARITY_HIGH         BIT8
#define  TSHUT_POLARITY_MASK         BIT24
#define TSADC_AUTO_SRC_CON           (TSADC_BASE + 0x000C)  /* TSADCV3_AUTO_SRC_CON */
#define TSADC_HT_INT_EN              (TSADC_BASE + 0x0014)  /* TSADCV3_HT_INT_EN */
#define TSADC_HSHUT_GPIO_INT_EN      (TSADC_BASE + 0x0018)  /* TSADCV3_HSHUT_GPIO_INT_EN */
#define TSADC_HSHUT_CRU_INT_EN       (TSADC_BASE + 0x001C)  /* TSADCV3_HSHUT_CRU_INT_EN */
#define TSADC_INT_PD                 (TSADC_BASE + 0x0024)  /* TSADCV3_INT_PD */
#define TSADC_HSHUT_PD               (TSADC_BASE + 0x0028)  /* TSADCV3_HSHUT_PD */
/*
 * Mainline's rk_tsadcv4_irq_ack () clears every HSHUT_PD bit but 16, and
 * documents none of them; any of [15:0] set counts as "already fired".
 */
#define  HSHUT_PD_STATUS             0xFFFF
#define TSADC_DATA(chn)              (TSADC_BASE + 0x002C + (chn) * 4)  /* TSADCV3_DATA */
#define TSADC_COMP_INT(chn)          (TSADC_BASE + 0x006C + (chn) * 4)  /* TSADCV3_COMP_INT */
#define TSADC_COMP_SHUT(chn)         (TSADC_BASE + 0x010C + (chn) * 4)  /* TSADCV3_COMP_SHUT */
#define TSADC_HIGHT_INT_DEBOUNCE     (TSADC_BASE + 0x014C)
#define TSADC_HIGHT_TSHUT_DEBOUNCE   (TSADC_BASE + 0x0150)
#define TSADC_AUTO_PERIOD            (TSADC_BASE + 0x0154)
#define TSADC_AUTO_PERIOD_HT         (TSADC_BASE + 0x0158)

/* Write-masked per-channel enables: bit chn, write enable bit 16 + chn */
#define CHN_EN(chn)                  (1U << (chn))
#define CHN_EN_MASK(chn)             (1U << (16 + (chn)))

#define TSADC_DATA_MASK              0x1FF                  /* TSADCV4_DATA_MASK */
#define TSADC_CHANNELS               7
#define TSADC_ALL_CHANNELS           ((1U << TSADC_CHANNELS) - 1)

/*
 * CRU (mainline clk-rk3588.c and rst-rk3588.c):
 *   PCLK_TSADC  CLKGATE_CON(12) bit 0
 *   CLK_TSADC   CLKGATE_CON(12) bit 1, CLKSEL_CON(41) mux bit 8
 *               (gpll_24m_p: 0 GPLL, 1 xin24m), divider bits [7:0]
 *   SRST_P_TSADC SOFTRST_CON(12) bit 0, SRST_TSADC bit 1
 * Gates and resets: 1 = gated / asserted, write enable in the upper half.
 */
#define TSADC_CRU_BASE               0xFD7C0000
#define CRU_CLKSEL_CON41             (TSADC_CRU_BASE + 0x0300 + 41 * 4)
#define CRU_CLKGATE_CON12            (TSADC_CRU_BASE + 0x0800 + 12 * 4)
#define CRU_SOFTRST_CON12            (TSADC_CRU_BASE + 0x0A00 + 12 * 4)
#define  TSADC_PCLK_BIT              BIT0
#define  TSADC_CLK_BIT               BIT1
/* GLB_RST_CON and GLBRST_ST: logged only, never written (TF-A owns them) */
#define CRU_GLBRST_ST                (TSADC_CRU_BASE + 0x0C04)
#define CRU_GLB_RST_CON              (TSADC_CRU_BASE + 0x0C10)

/* assigned-clock-rates = <2000000> in rk3588-base.dtsi: xin24m / 12 */
#define CLK_TSADC_SEL_XIN24M         BIT8
#define CLK_TSADC_DIV_24M_TO_2M      11

/*
 * TSADCV6_AUTO_PERIOD_TIME: 5000 TSADC clocks, 2.5 ms at 2 MHz.  The
 * debounce counts are TSADCV2_HIGHT_*_DEBOUNCE_COUNT.
 */
#define TSADC_PERIOD                 5000
#define TSADC_DEBOUNCE               4

/*
 * Before anything is read: 20 periods, five times the TSHUT debounce, so
 * every channel has a sample and a comparator that would fire has fired.
 */
#define TSADC_SETTLE_US              50000

/* After routing: the status is read again once more than a debounce later */
#define TSADC_RECHECK_US             25000

/*
 * The GPU option's shutdown temperature where the board sets none: the
 * TaishanPi 4M's 110 C, under the 120 C of rk3588-base.dtsi
 * (rockchip,hw-tshut-temp) and its 115 C gpu-crit trip.
 */
#define TSHUT_TEMP_GPU               110000

STATIC BOOLEAN  mTshutArmed = FALSE;

typedef struct {
  UINT32    Code;
  INT32     Temp;     // millidegrees Celsius
} TSADC_TABLE;

/* rk3588_code_table, ADC_INCREMENT */
STATIC CONST TSADC_TABLE  mRk3588CodeTable[] = {
  { 0,               -40000 },
  { 215,             -40000 },
  { 285,             25000  },
  { 350,             85000  },
  { 395,             125000 },
  { TSADC_DATA_MASK, 125000 },
};

#define TABLE_LENGTH  (sizeof (mRk3588CodeTable) / sizeof (mRk3588CodeTable[0]))

STATIC CONST CHAR8  *mChannelName[TSADC_CHANNELS] = {
  "top", "big0", "big1", "little", "center", "gpu", "npu"
};

/**
  rk_tsadcv2_temp_to_code () for an ADC_INCREMENT table: the code for Temp,
  interpolated between the entries around it.  The last entry is not
  used; a temperature outside -40..125 C gives TSADC_DATA_MASK.
**/
STATIC
UINT32
TsadcTempToCode (
  IN INT32  Temp
  )
{
  UINTN  Index;

  if ((Temp < mRk3588CodeTable[0].Temp) || (Temp > mRk3588CodeTable[TABLE_LENGTH - 2].Temp)) {
    return TSADC_DATA_MASK;
  }

  for (Index = 1; Index < TABLE_LENGTH - 1; Index++) {
    if (Temp == mRk3588CodeTable[Index].Temp) {
      return mRk3588CodeTable[Index].Code;
    }

    if (Temp < mRk3588CodeTable[Index].Temp) {
      return mRk3588CodeTable[Index - 1].Code +
             (UINT32)(((mRk3588CodeTable[Index].Code - mRk3588CodeTable[Index - 1].Code) *
                       (UINT32)(Temp - mRk3588CodeTable[Index - 1].Temp)) /
                      (UINT32)(mRk3588CodeTable[Index].Temp - mRk3588CodeTable[Index - 1].Temp));
    }
  }

  return TSADC_DATA_MASK;
}

/**
  rk_tsadcv2_code_to_temp () for an ADC_INCREMENT table.

  @retval TRUE   *Temp is the temperature, in millidegrees.
  @retval FALSE  The code is below the table (no valid sample yet).
**/
STATIC
BOOLEAN
TsadcCodeToTemp (
  IN  UINT32  Code,
  OUT INT32   *Temp
  )
{
  UINTN  Index;

  Code &= TSADC_DATA_MASK;
  if (Code < mRk3588CodeTable[1].Code) {
    return FALSE;
  }

  for (Index = 2; Index < TABLE_LENGTH; Index++) {
    if (Code <= mRk3588CodeTable[Index].Code) {
      *Temp = mRk3588CodeTable[Index - 1].Temp +
              (INT32)(((UINT32)(mRk3588CodeTable[Index].Temp - mRk3588CodeTable[Index - 1].Temp) *
                       (Code - mRk3588CodeTable[Index - 1].Code)) /
                      (mRk3588CodeTable[Index].Code - mRk3588CodeTable[Index - 1].Code));
      return TRUE;
    }
  }

  return FALSE;
}

/**
  Clocks on at the DT's 2 MHz, then rockchip_thermal_reset_controller ():
  every TSADC register back to its reset value, including the latched
  status in INT_PD and HSHUT_PD that a bootloader may have left behind.
**/
STATIC
VOID
TsadcResetController (
  VOID
  )
{
  MmioWrite32 (CRU_CLKSEL_CON41, ((BIT8 | 0xFF) << 16) | CLK_TSADC_SEL_XIN24M | CLK_TSADC_DIV_24M_TO_2M);
  MmioWrite32 (CRU_CLKGATE_CON12, (TSADC_PCLK_BIT | TSADC_CLK_BIT) << 16);

  MmioWrite32 (CRU_SOFTRST_CON12, ((TSADC_PCLK_BIT | TSADC_CLK_BIT) << 16) | TSADC_PCLK_BIT | TSADC_CLK_BIT);
  MicroSecondDelay (10);
  MmioWrite32 (CRU_SOFTRST_CON12, (TSADC_PCLK_BIT | TSADC_CLK_BIT) << 16);
  MicroSecondDelay (10);
}

/**
  rk_tsadcv8_initialize () with TSHUT_LOW_ACTIVE (rockchip,hw-tshut-polarity
  = <0> in rk3588-base.dtsi).  AUTO_EN stays off.
**/
STATIC
VOID
TsadcInitialize (
  VOID
  )
{
  MmioWrite32 (TSADC_AUTO_PERIOD, TSADC_PERIOD);
  MmioWrite32 (TSADC_AUTO_PERIOD_HT, TSADC_PERIOD);
  MmioWrite32 (TSADC_HIGHT_INT_DEBOUNCE, TSADC_DEBOUNCE);
  MmioWrite32 (TSADC_HIGHT_TSHUT_DEBOUNCE, TSADC_DEBOUNCE);
  MmioWrite32 (TSADC_AUTO_CON, TSHUT_POLARITY_MASK);
}

/**
  Read every channel.

  @retval TRUE  Every channel has a valid sample below Threshold.
**/
STATIC
BOOLEAN
TsadcReadAll (
  IN  INT32   Threshold,
  OUT UINT32  Code[TSADC_CHANNELS],
  OUT INT32   Temp[TSADC_CHANNELS]
  )
{
  UINT32   Chn;
  BOOLEAN  Below;

  Below = TRUE;
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    Code[Chn] = MmioRead32 (TSADC_DATA (Chn)) & TSADC_DATA_MASK;
    Temp[Chn] = 0;
    if (!TsadcCodeToTemp (Code[Chn], &Temp[Chn]) || (Temp[Chn] >= Threshold)) {
      Below = FALSE;
    }
  }

  return Below;
}

/**
  Take the shutdown off the CRU (and the GPIO) and say why.  Sampling goes
  on, so the ACPI thermal zones still read.
**/
STATIC
VOID
TsadcDisarm (
  IN CONST CHAR8  *Why
  )
{
  UINT32  HshutPd;
  UINT32  Chn;

  HshutPd = MmioRead32 (TSADC_HSHUT_PD);
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    MmioWrite32 (TSADC_HSHUT_CRU_INT_EN, CHN_EN_MASK (Chn));
    MmioWrite32 (TSADC_HSHUT_GPIO_INT_EN, CHN_EN_MASK (Chn));
  }

  DEBUG ((
    DEBUG_ERROR,
    "TSADC: TSHUT NOT armed (%a): HSHUT_PD 0x%x INT_PD 0x%x DATA %u %u %u %u %u %u %u "
    "COMP_SHUT0 0x%x AUTO_CON 0x%x AUTO_SRC_CON 0x%x\n",
    Why,
    HshutPd,
    MmioRead32 (TSADC_INT_PD),
    MmioRead32 (TSADC_DATA (0)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_DATA (1)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_DATA (2)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_DATA (3)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_DATA (4)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_DATA (5)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_DATA (6)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_COMP_SHUT (0)),
    MmioRead32 (TSADC_AUTO_CON),
    MmioRead32 (TSADC_AUTO_SRC_CON)
    ));
}

STATIC
VOID
TsadcLogTemperatures (
  IN CONST CHAR8  *When,
  IN UINT32       Code[TSADC_CHANNELS],
  IN INT32        Temp[TSADC_CHANNELS]
  )
{
  UINT32  Chn;

  DEBUG ((DEBUG_INFO, "TSADC: %a:", When));
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    DEBUG ((DEBUG_INFO, " %a %d mC (%u)", mChannelName[Chn], Temp[Chn], Code[Chn]));
  }

  DEBUG ((DEBUG_INFO, "\n"));
}

/**
  Start the TSADC sampling all seven channels and, if Threshold is not 0,
  arm the hardware thermal shutdown at that temperature.

  CRU mode, as rk3588-base.dtsi gives Linux (rockchip,hw-tshut-mode = <0>,
  polarity <0>): the shutdown resets the SoC through the CRU, the TSHUT pin
  is not touched, so a wrong pin setup cannot hold the board in reset or
  power it off at every boot.

  The sequence is rockchip_thermal_probe ()'s, with the lesson of the
  RK3566 (TaishanPi 1M) port, which looped at 55 C when the shutdown was
  routed onto a TSHUT status latched while COMP_SHUT still held its reset
  value:

   1. rockchip_thermal_reset_controller (): no stale status;
   2. rk_tsadcv8_initialize (): AUTO_EN off, polarity low;
   3. per channel rk_tsadcv3_tshut_temp (): COMP_SHUT before the channel's
      AUTO_SRC_CON enable (COMP_INT too, the same code; HT_INT_EN stays 0,
      so its status is only an early warning in the log);
   4. rk_tsadcv4_control (true);

  then, which mainline does not do: wait TSADC_SETTLE_US with the shutdown
  not routed and route it (rk_tsadcv4_tshut_mode (TSHUT_MODE_CRU)) only if
  HSHUT_PD is clear and every channel reads valid and below the threshold.
  Otherwise nothing is routed and the reason is logged.  After routing
  HSHUT_PD is read once more and the routing taken off if anything is set.

  @param[in] Threshold  Shutdown temperature in millidegrees, 0 for none.

  @retval TRUE   The shutdown is armed.
  @retval FALSE  It is not: Threshold is 0 or the log says why.
**/
BOOLEAN
EFIAPI
TsadcInit (
  IN INT32  Threshold
  )
{
  UINT32   ShutCode;
  UINT32   Chn;
  UINT32   Code[TSADC_CHANNELS];
  INT32    Temp[TSADC_CHANNELS];
  UINT32   HshutPd;
  UINT32   CruEn;
  UINT32   GpioEn;
  UINT32   SrcCon;
  UINT32   AutoCon;
  BOOLEAN  Below;
  BOOLEAN  Ok;

  mTshutArmed = FALSE;
  ShutCode    = TSADC_DATA_MASK;
  if (Threshold != 0) {
    ShutCode = TsadcTempToCode (Threshold);
    if (ShutCode == TSADC_DATA_MASK) {
      DEBUG ((DEBUG_ERROR, "TSADC: TSHUT %d mC is outside the RK3588 table, not armed\n", Threshold));
      Threshold = 0;
    }
  }

  DEBUG ((
    DEBUG_INFO,
    "TSADC: before reset CLKSEL41 0x%x CLKGATE12 0x%x SOFTRST12 0x%x GLB_RST_CON 0x%x GLBRST_ST 0x%x\n",
    MmioRead32 (CRU_CLKSEL_CON41),
    MmioRead32 (CRU_CLKGATE_CON12),
    MmioRead32 (CRU_SOFTRST_CON12),
    MmioRead32 (CRU_GLB_RST_CON),
    MmioRead32 (CRU_GLBRST_ST)
    ));

  TsadcResetController ();
  TsadcInitialize ();

  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    MmioWrite32 (TSADC_COMP_INT (Chn), ShutCode);
    MmioWrite32 (TSADC_COMP_SHUT (Chn), ShutCode);
    MmioWrite32 (TSADC_AUTO_SRC_CON, CHN_EN (Chn) | CHN_EN_MASK (Chn));
  }

  MmioWrite32 (TSADC_AUTO_CON, AUTO_EN | AUTO_EN_MASK);

  //
  // The shutdown is not routed yet: let the comparators run.
  //
  MicroSecondDelay (TSADC_SETTLE_US);
  Below   = TsadcReadAll ((Threshold != 0) ? Threshold : MAX_INT32, Code, Temp);
  HshutPd = MmioRead32 (TSADC_HSHUT_PD);
  TsadcLogTemperatures ("sampling", Code, Temp);

  if (Threshold == 0) {
    DEBUG ((DEBUG_INFO, "TSADC: no hardware thermal shutdown asked for\n"));
    return FALSE;
  }

  if ((HshutPd & HSHUT_PD_STATUS) != 0) {
    TsadcDisarm ("status set before routing");
    return FALSE;
  }

  if (!Below) {
    TsadcDisarm ("a channel is invalid or not below the threshold");
    return FALSE;
  }

  // rk_tsadcv4_tshut_mode (chn, TSHUT_MODE_CRU)
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    MmioWrite32 (TSADC_HSHUT_GPIO_INT_EN, CHN_EN_MASK (Chn));
    MmioWrite32 (TSADC_HSHUT_CRU_INT_EN, CHN_EN (Chn) | CHN_EN_MASK (Chn));
  }

  MicroSecondDelay (TSADC_RECHECK_US);
  HshutPd = MmioRead32 (TSADC_HSHUT_PD);
  if ((HshutPd & HSHUT_PD_STATUS) != 0) {
    TsadcDisarm ("status set after routing");
    return FALSE;
  }

  //
  // Read back.
  //
  CruEn   = MmioRead32 (TSADC_HSHUT_CRU_INT_EN);
  GpioEn  = MmioRead32 (TSADC_HSHUT_GPIO_INT_EN);
  SrcCon  = MmioRead32 (TSADC_AUTO_SRC_CON);
  AutoCon = MmioRead32 (TSADC_AUTO_CON);
  Ok      = ((AutoCon & AUTO_EN) != 0) &&
            ((AutoCon & TSHUT_POLARITY_HIGH) == 0) &&
            ((SrcCon & TSADC_ALL_CHANNELS) == TSADC_ALL_CHANNELS) &&
            ((CruEn & TSADC_ALL_CHANNELS) == TSADC_ALL_CHANNELS) &&
            ((GpioEn & TSADC_ALL_CHANNELS) == 0);
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    Ok = Ok && ((MmioRead32 (TSADC_COMP_SHUT (Chn)) & TSADC_DATA_MASK) == ShutCode);
  }

  DEBUG ((
    Ok ? DEBUG_INFO : DEBUG_ERROR,
    "TSADC: TSHUT %a: %d mC (code %u) on 7 channels, CRU reset; COMP_SHUT0 0x%x AUTO_SRC_CON 0x%x "
    "HSHUT_CRU_INT_EN 0x%x HSHUT_GPIO_INT_EN 0x%x HSHUT_PD 0x%x INT_PD 0x%x AUTO_CON 0x%x "
    "TSHUT_DEBOUNCE %u GLB_RST_CON 0x%x\n",
    Ok ? "armed" : "NOT as written",
    Threshold,
    ShutCode,
    MmioRead32 (TSADC_COMP_SHUT (0)),
    SrcCon,
    CruEn,
    GpioEn,
    HshutPd,
    MmioRead32 (TSADC_INT_PD),
    AutoCon,
    MmioRead32 (TSADC_HIGHT_TSHUT_DEBOUNCE),
    MmioRead32 (CRU_GLB_RST_CON)
    ));

  mTshutArmed = Ok;
  return Ok;
}

/**
  Make sure the hardware thermal shutdown is armed, for the GPU option: at
  PcdTsadcTshutTemp, or TSHUT_TEMP_GPU on a board that sets none.  Does
  nothing when TsadcInit () has already armed it.
**/
BOOLEAN
EFIAPI
TsadcArmTshut (
  VOID
  )
{
  INT32  Threshold;

  if (mTshutArmed) {
    return TRUE;
  }

  Threshold = (INT32)FixedPcdGet32 (PcdTsadcTshutTemp);
  return TsadcInit ((Threshold != 0) ? Threshold : TSHUT_TEMP_GPU);
}

//
// "Thermal Sensor Driver" (PcdAcpiThermalSensor): AcpiPlatformDxe reads it to
// decide whether Windows reads the thermal zones through the rktsadc driver
// (AcpiTables/Thermal.asl, TSDV).  "GPU Thermal Throttling"
// (PcdAcpiGpuCooling): whether it installs the GPU passive cooling SSDT
// (AcpiTables/GpuCool.asl).
//
VOID
EFIAPI
SetupThermalVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  if (FixedPcdGetBool (PcdAcpiThermalSensorSupported)) {
    Size   = sizeof (Var8);
    Status = gRT->GetVariable (L"AcpiThermalSensor", &gRK3588DxeFormSetGuid, NULL, &Size, &Var8);
    if (EFI_ERROR (Status) || (Var8 > 1)) {
      Status = PcdSet8S (PcdAcpiThermalSensor, FixedPcdGet8 (PcdAcpiThermalSensorDefault));
      ASSERT_EFI_ERROR (Status);
    }
  }

  if (FixedPcdGetBool (PcdAcpiGpuCoolingSupported)) {
    Size   = sizeof (Var8);
    Status = gRT->GetVariable (L"AcpiGpuCooling", &gRK3588DxeFormSetGuid, NULL, &Size, &Var8);
    if (EFI_ERROR (Status) || (Var8 > 1)) {
      Status = PcdSet8S (PcdAcpiGpuCooling, FixedPcdGet8 (PcdAcpiGpuCoolingDefault));
      ASSERT_EFI_ERROR (Status);
    }
  }
}
