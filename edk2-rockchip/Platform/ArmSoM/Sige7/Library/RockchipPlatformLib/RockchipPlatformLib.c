/** @file
*
*  Copyright (c) 2021, Rockchip Limited. All rights reserved.
*  Copyright (c) 2023-2024, Mario Bălănică <mariobalanica02@gmail.com>
*  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
*
**/

#include <Base.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/GpioLib.h>
#include <Library/RK806.h>
#include <Library/Rk3588Pcie.h>
#include <Library/PWMLib.h>
#include <Soc.h>
#include <VarStoreData.h>

/*
 * Written: only the rails for which rk3588-armsom-sige7.dts gives one fixed
 * voltage. The PMIC rails it leaves open stay as they are at power-on, see
 * mRailsLeftAlone.
 */
static struct regulator_init_data  rk806_init_data[] = {
  RK8XX_VOLTAGE_INIT (MASTER_BUCK7,  2000000), // vcc_2v0_pldo_s3
  RK8XX_VOLTAGE_INIT (MASTER_BUCK8,  3300000), // vcc_3v3_s3
  RK8XX_VOLTAGE_INIT (MASTER_BUCK10, 1800000), // vcc_1v8_s3

  RK8XX_VOLTAGE_INIT (MASTER_NLDO1,  750000),  // vdd_0v75_s3
  RK8XX_VOLTAGE_INIT (MASTER_NLDO2,  850000),  // vdd_ddr_pll_s0
  RK8XX_VOLTAGE_INIT (MASTER_NLDO3,  750000),  // avdd_0v75_s0
  RK8XX_VOLTAGE_INIT (MASTER_NLDO4,  850000),  // vdd_0v85_s0
  RK8XX_VOLTAGE_INIT (MASTER_NLDO5,  750000),  // vdd_0v75_s0

  RK8XX_VOLTAGE_INIT (MASTER_PLDO1,  1800000), // avcc_1v8_s0
  RK8XX_VOLTAGE_INIT (MASTER_PLDO2,  1800000), // vcc_1v8_s0
  RK8XX_VOLTAGE_INIT (MASTER_PLDO3,  1200000), // avdd_1v2_s0
  RK8XX_VOLTAGE_INIT (MASTER_PLDO4,  3300000), // vcc_3v3_s0
  RK8XX_VOLTAGE_INIT (MASTER_PLDO6,  1800000), // pldo6_s3
};

typedef struct {
  INT32          Id;
  CONST CHAR8    *Name;
} SIGE7_RAIL;

STATIC CONST SIGE7_RAIL  mRailsLeftAlone[] = {
  { MASTER_BUCK1, "BUCK1 vdd_gpu_s0 (550-950 mV)"      },
  { MASTER_BUCK2, "BUCK2 vdd_cpu_lit_s0 (550-950 mV)"  },
  { MASTER_BUCK3, "BUCK3 vdd_log_s0 (675-750 mV)"      },
  { MASTER_BUCK4, "BUCK4 vdd_vdenc_s0 (550-950 mV)"    },
  { MASTER_BUCK5, "BUCK5 vdd_ddr_s0 (675-900 mV)"      },
  { MASTER_BUCK6, "BUCK6 vdd2_ddr_s3 (feedback)"       },
  { MASTER_BUCK9, "BUCK9 vddq_ddr_s0 (feedback)"       },
  { MASTER_PLDO5, "PLDO5 vccio_sd_s0 (1800-3300 mV)"   }
};

VOID
EFIAPI
SdmmcIoMux (
  VOID
  )
{
  /* sdmmc0 iomux (microSD socket) */
  BUS_IOC->GPIO4D_IOMUX_SEL_L  = (0xFFFFUL << 16) | (0x1111); // SDMMC_D0,SDMMC_D1,SDMMC_D2,SDMMC_D3
  BUS_IOC->GPIO4D_IOMUX_SEL_H  = (0x00FFUL << 16) | (0x0011); // SDMMC_CLK,SDMMC_CMD
  PMU1_IOC->GPIO0A_IOMUX_SEL_H = (0x000FUL << 16) | (0x0001); // SDMMC_DET
}

VOID
EFIAPI
SdhciEmmcIoMux (
  VOID
  )
{
  /* sdhci0 iomux (eMMC socket) */
  BUS_IOC->GPIO2A_IOMUX_SEL_L = (0xFFFFUL << 16) | (0x1111); // EMMC_CMD,EMMC_CLKOUT,EMMC_DATASTROBE,EMMC_RSTN
  BUS_IOC->GPIO2D_IOMUX_SEL_L = (0xFFFFUL << 16) | (0x1111); // EMMC_D0,EMMC_D1,EMMC_D2,EMMC_D3
  BUS_IOC->GPIO2D_IOMUX_SEL_H = (0xFFFFUL << 16) | (0x1111); // EMMC_D4,EMMC_D5,EMMC_D6,EMMC_D7
}

#define NS_CRU_BASE       0xFD7C0000
#define CRU_CLKSEL_CON59  0x03EC

VOID
EFIAPI
Rk806SpiIomux (
  VOID
  )
{
  /* io mux */
  // BUS_IOC->GPIO1A_IOMUX_SEL_H = (0xFFFFUL << 16) | 0x8888;
  // BUS_IOC->GPIO1B_IOMUX_SEL_L = (0x000FUL << 16) | 0x0008;
  PMU1_IOC->GPIO0A_IOMUX_SEL_H = (0x0FF0UL << 16) | 0x0110; // SPI2_CLK_M2, SPI2_MOSI_M2
  /*
   * SPI2_CSN0_M2 and SPI2_MISO_M2 only. GPIO0_B0 is the HYM8563 INT#, so it
   * must stay a GPIO input and not become SPI2_CSN1_M2.
   */
  PMU1_IOC->GPIO0B_IOMUX_SEL_L = (0xF0F0UL << 16) | 0x1010;
  MmioWrite32 (NS_CRU_BASE + CRU_CLKSEL_CON59, (0x00C0UL << 16) | 0x0080);
}

VOID
EFIAPI
Rk806Configure (
  VOID
  )
{
  UINTN   RegCfgIndex;
  UINT32  Microvolts;

  RK806Init ();

  //
  // For the first start on a board: what the PMIC came up with. BUCK6 and
  // BUCK9 are set by feedback resistors in the reference design; what their
  // registers say need not be the voltage at the output.
  //
  for (RegCfgIndex = 0; RegCfgIndex < ARRAY_SIZE (mRailsLeftAlone); RegCfgIndex++) {
    if (RETURN_ERROR (RK806GetVoltage (mRailsLeftAlone[RegCfgIndex].Id, &Microvolts))) {
      DEBUG ((DEBUG_ERROR, "Sige7: %a: not read\n", mRailsLeftAlone[RegCfgIndex].Name));
    } else {
      DEBUG ((DEBUG_ERROR, "Sige7: %a left at %u uV\n", mRailsLeftAlone[RegCfgIndex].Name, Microvolts));
    }
  }

  RK806PinSetFunction (MASTER, 1, 2); // rk806_dvs1_pwrdn

  for (RegCfgIndex = 0; RegCfgIndex < ARRAY_SIZE (rk806_init_data); RegCfgIndex++) {
    RK806RegulatorInit (rk806_init_data[RegCfgIndex]);
  }
}

VOID
EFIAPI
SetCPULittleVoltage (
  IN UINT32  Microvolts
  )
{
  struct regulator_init_data  Rk806CpuLittleSupply =
    RK8XX_VOLTAGE_INIT (MASTER_BUCK2, Microvolts);

  RK806RegulatorInit (Rk806CpuLittleSupply);
}

VOID
EFIAPI
NorFspiIomux (
  VOID
  )
{
  /*
   * No SPI NOR here (RK_NOR_FLASH_ENABLE is FALSE). The FSPI M1 pins would
   * take GPIO2_B4, the SDA of the USB-C controller.
   */
}

VOID
EFIAPI
GmacIomux (
  IN UINT32  Id
  )
{
  /* No GMAC here */
}

VOID
EFIAPI
GmacIoPhyReset (
  UINT32   Id,
  BOOLEAN  Enable
  )
{
  /* No GMAC here */
}

VOID
EFIAPI
NorFspiEnableClock (
  UINT32  *CruBase
  )
{
  UINTN  BaseAddr = (UINTN)CruBase;

  MmioWrite32 (BaseAddr + 0x087C, 0x0E000000);
}

VOID
EFIAPI
I2cIomux (
  UINT32  id
  )
{
  switch (id) {
    case 0:
      GpioPinSetFunction (0, GPIO_PIN_PD1, 3); // i2c0_scl_m2
      GpioPinSetFunction (0, GPIO_PIN_PD2, 3); // i2c0_sda_m2
      break;
    case 1:
      GpioPinSetFunction (0, GPIO_PIN_PD4, 9); // i2c1_scl_m2
      GpioPinSetFunction (0, GPIO_PIN_PD5, 9); // i2c1_sda_m2
      break;
    case 4:
      GpioPinSetFunction (2, GPIO_PIN_PB5, 9); // i2c4_scl_m1
      GpioPinSetFunction (2, GPIO_PIN_PB4, 9); // i2c4_sda_m1
      break;
    case 6:
      GpioPinSetFunction (0, GPIO_PIN_PD0, 9); // i2c6_scl_m0
      GpioPinSetFunction (0, GPIO_PIN_PC7, 9); // i2c6_sda_m0
      break;
    case 7:
      GpioPinSetFunction (1, GPIO_PIN_PD0, 9); // i2c7_scl_m0
      GpioPinSetFunction (1, GPIO_PIN_PD1, 9); // i2c7_sda_m0
      break;
    default:
      break;
  }
}

VOID
EFIAPI
UsbPortPowerEnable (
  VOID
  )
{
  DEBUG ((DEBUG_INFO, "UsbPortPowerEnable called\n"));

  /* vcc5v0_host: both USB-A ports */
  GpioPinWrite (4, GPIO_PIN_PB0, TRUE);
  GpioPinSetDirection (4, GPIO_PIN_PB0, GPIO_PIN_OUTPUT);

  /*
   * The USB-C port's 5 V switch, GPIO2_B6, is not turned on here: the port
   * may be plugged into a PC, for MaskROM. UsbDpPhyDxe turns it on for a
   * device it finds there, with "USB-C DisplayPort" on.
   */
}

VOID
EFIAPI
Usb2PhyResume (
  VOID
  )
{
  MmioWrite32 (0xfd5d0008, 0x20000000);
  MmioWrite32 (0xfd5d4008, 0x20000000);
  MmioWrite32 (0xfd5d8008, 0x20000000);
  MmioWrite32 (0xfd5dc008, 0x20000000);
  MmioWrite32 (0xfd7f0a10, 0x07000700);
  MmioWrite32 (0xfd7f0a10, 0x07000000);
}

VOID
EFIAPI
PcieIoInit (
  UINT32  Segment
  )
{
  /* Set reset and power IO to gpio output mode */
  switch (Segment) {
    case PCIE_SEGMENT_PCIE30X4: // M.2 M Key
      GpioPinSetDirection (4, GPIO_PIN_PB6, GPIO_PIN_OUTPUT);
      /* vcc3v3_pcie30 */
      GpioPinSetDirection (1, GPIO_PIN_PA4, GPIO_PIN_OUTPUT);
      break;
    case PCIE_SEGMENT_PCIE20L0: // RTL8125, right port
      GpioPinSetDirection (4, GPIO_PIN_PA5, GPIO_PIN_OUTPUT);
      break;
    case PCIE_SEGMENT_PCIE20L1: // AP6275P Wi-Fi
      GpioPinSetDirection (3, GPIO_PIN_PD4, GPIO_PIN_OUTPUT);
      /*
       * WL_REG_ON. Not in mainline's device tree; from ArmSoM's 6.1 kernel
       * (vcc3v3_pcie20_wifi, WIFI,poweren_gpio).
       */
      GpioPinSetDirection (0, GPIO_PIN_PC4, GPIO_PIN_OUTPUT);
      break;
    case PCIE_SEGMENT_PCIE20L2: // RTL8125, left port
      GpioPinSetDirection (3, GPIO_PIN_PB0, GPIO_PIN_OUTPUT);
      break;
    default:
      break;
  }
}

VOID
EFIAPI
PciePowerEn (
  UINT32   Segment,
  BOOLEAN  Enable
  )
{
  switch (Segment) {
    case PCIE_SEGMENT_PCIE30X4:
      GpioPinWrite (1, GPIO_PIN_PA4, Enable);
      break;
    case PCIE_SEGMENT_PCIE20L1:
      GpioPinWrite (0, GPIO_PIN_PC4, Enable);
      break;
    default:
      /* The Ethernet controllers' supply is always on */
      break;
  }
}

VOID
EFIAPI
PciePeReset (
  UINT32   Segment,
  BOOLEAN  Enable
  )
{
  switch (Segment) {
    case PCIE_SEGMENT_PCIE30X4:
      GpioPinWrite (4, GPIO_PIN_PB6, !Enable);
      break;
    case PCIE_SEGMENT_PCIE20L0:
      GpioPinWrite (4, GPIO_PIN_PA5, !Enable);
      break;
    case PCIE_SEGMENT_PCIE20L1:
      GpioPinWrite (3, GPIO_PIN_PD4, !Enable);
      break;
    case PCIE_SEGMENT_PCIE20L2:
      GpioPinWrite (3, GPIO_PIN_PB0, !Enable);
      break;
    default:
      break;
  }
}

VOID
EFIAPI
HdmiTxIomux (
  IN UINT32  Id
  )
{
  switch (Id) {
    case 0:
      GpioPinSetFunction (4, GPIO_PIN_PC1, 5); // hdmim0_tx0_cec
      GpioPinSetPull (4, GPIO_PIN_PC1, GPIO_PIN_PULL_NONE);
      GpioPinSetFunction (1, GPIO_PIN_PA5, 5); // hdmim0_tx0_hpd
      GpioPinSetPull (1, GPIO_PIN_PA5, GPIO_PIN_PULL_NONE);
      GpioPinSetFunction (4, GPIO_PIN_PB7, 5); // hdmim0_tx0_scl
      GpioPinSetPull (4, GPIO_PIN_PB7, GPIO_PIN_PULL_NONE);
      GpioPinSetFunction (4, GPIO_PIN_PC0, 5); // hdmim0_tx0_sda
      GpioPinSetPull (4, GPIO_PIN_PC0, GPIO_PIN_PULL_NONE);
      /* FRL enable is active low: drive high for TMDS, as Linux does */
      GpioPinSetFunction (4, GPIO_PIN_PB1, 0);
      GpioPinWrite (4, GPIO_PIN_PB1, TRUE);
      GpioPinSetDirection (4, GPIO_PIN_PB1, GPIO_PIN_OUTPUT);
      break;
  }
}

PWM_DATA  pwm_data = {
  .ControllerID = PWM_CONTROLLER0,
  .ChannelID    = PWM_CHANNEL1,
  .PeriodNs     = 50000,
  .DutyNs       = 50000,
  .Polarity     = FALSE,
}; // PWM1

VOID
EFIAPI
PwmFanIoSetup (
  VOID
  )
{
  GpioPinSetFunction (0, GPIO_PIN_PC0, 3); // pwm1_m0
  RkPwmSetConfig (&pwm_data);
  RkPwmEnable (&pwm_data);
}

VOID
EFIAPI
PwmFanSetSpeed (
  IN UINT32  Percentage
  )
{
  pwm_data.DutyNs = pwm_data.PeriodNs * Percentage / 100;
  RkPwmSetConfig (&pwm_data);
}

VOID
EFIAPI
PlatformInitLeds (
  VOID
  )
{
  /* Green, the status LED, and red; both active high */
  GpioPinWrite (0, GPIO_PIN_PB7, FALSE);
  GpioPinSetDirection (0, GPIO_PIN_PB7, GPIO_PIN_OUTPUT);
  GpioPinWrite (4, GPIO_PIN_PC5, FALSE);
  GpioPinSetDirection (4, GPIO_PIN_PC5, GPIO_PIN_OUTPUT);
}

VOID
EFIAPI
PlatformSetStatusLed (
  IN BOOLEAN  Enable
  )
{
  GpioPinWrite (0, GPIO_PIN_PB7, Enable);
}

CONST EFI_GUID *
EFIAPI
PlatformGetDtbFileGuid (
  IN UINT32  CompatMode
  )
{
  STATIC CONST EFI_GUID  MainlineDtbFileGuid = {
    // DeviceTree/Mainline.inf
    0xe0b77cae, 0xde99, 0x4b76, { 0xbd, 0xe3, 0x4e, 0xf9, 0x80, 0xe4, 0xaf, 0x3f }
  };

  switch (CompatMode) {
    case FDT_COMPAT_MODE_MAINLINE:
      return &MainlineDtbFileGuid;
  }

  return NULL;
}

/*
 * Bluetooth of the AP6275P for an OS without a UART driver
 * (AcpiTables/Bluetooth.asl): the pins of UART6 M1 and its clock from the
 * 24 MHz oscillator. Linux sets both itself.
 *
 * clk-rk3588.c: clk_uart6 CLKSEL_CON(53) [1:0], 2 = xin24m; gates pclk_uart6
 * CLKGATE_CON(12) bit 7, sclk_uart6 CLKGATE_CON(13) bit 12.
 */
#define CRU_CLKSEL_CON53   0x03D4
#define CRU_CLKGATE_CON12  0x0830
#define CRU_CLKGATE_CON13  0x0834

STATIC
VOID
BluetoothInit (
  VOID
  )
{
  GpioPinSetFunction (1, GPIO_PIN_PA0, 10); // uart6_rx_m1
  GpioPinSetPull (1, GPIO_PIN_PA0, GPIO_PIN_PULL_UP);
  GpioPinSetFunction (1, GPIO_PIN_PA1, 10); // uart6_tx_m1
  GpioPinSetPull (1, GPIO_PIN_PA1, GPIO_PIN_PULL_UP);
  GpioPinSetFunction (1, GPIO_PIN_PA2, 10); // uart6m1_rtsn
  GpioPinSetFunction (1, GPIO_PIN_PA3, 10); // uart6m1_ctsn

  MmioWrite32 (NS_CRU_BASE + CRU_CLKSEL_CON53, (0x3UL << 16) | 0x2);
  MmioWrite32 (NS_CRU_BASE + CRU_CLKGATE_CON12, BIT7 << 16);
  MmioWrite32 (NS_CRU_BASE + CRU_CLKGATE_CON13, BIT12 << 16);
}

VOID
EFIAPI
PlatformEarlyInit (
  VOID
  )
{
  GpioPinSetFunction (1, GPIO_PIN_PD5, 0); // headphone jack detect
  BluetoothInit ();
}
