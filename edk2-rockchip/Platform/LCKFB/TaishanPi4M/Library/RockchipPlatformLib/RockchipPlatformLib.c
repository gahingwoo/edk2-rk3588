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
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/RK806.h>
#include <Library/Rk3588Pcie.h>
#include <Library/PWMLib.h>
#include <Soc.h>
#include <VarStoreData.h>

static struct regulator_init_data  rk806_init_data[] = {
  /* Master PMIC */
  RK8XX_VOLTAGE_INIT (MASTER_BUCK1,  750000),
  RK8XX_VOLTAGE_INIT (MASTER_BUCK3,  750000),
  RK8XX_VOLTAGE_INIT (MASTER_BUCK4,  750000),
  RK8XX_VOLTAGE_INIT (MASTER_BUCK5,  850000),
  // RK8XX_VOLTAGE_INIT(MASTER_BUCK6, 750000),
  RK8XX_VOLTAGE_INIT (MASTER_BUCK7,  2000000),
  RK8XX_VOLTAGE_INIT (MASTER_BUCK8,  3300000),
  RK8XX_VOLTAGE_INIT (MASTER_BUCK10, 1800000),

  RK8XX_VOLTAGE_INIT (MASTER_NLDO1,  750000),
  RK8XX_VOLTAGE_INIT (MASTER_NLDO2,  850000),
  /* hdmi_vdda_0v85_s0 */
  RK8XX_VOLTAGE_INIT (MASTER_NLDO3,  837500),
  RK8XX_VOLTAGE_INIT (MASTER_NLDO4,  850000),
  RK8XX_VOLTAGE_INIT (MASTER_NLDO5,  750000),

  RK8XX_VOLTAGE_INIT (MASTER_PLDO1,  1800000),
  RK8XX_VOLTAGE_INIT (MASTER_PLDO2,  1800000),
  RK8XX_VOLTAGE_INIT (MASTER_PLDO3,  1200000),
  RK8XX_VOLTAGE_INIT (MASTER_PLDO4,  3300000),
  RK8XX_VOLTAGE_INIT (MASTER_PLDO5,  3300000),
  RK8XX_VOLTAGE_INIT (MASTER_PLDO6,  1800000),

  /* No dual PMICs on this platform */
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
#define CRU_CLKSEL_CON78  0x0438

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
   * SPI2_CSN0_M2 and SPI2_MISO_M2 only. GPIO0_B0 is the HYM8563 INT#
   * (open drain, active low), so it must stay a GPIO input and not
   * become SPI2_CSN1_M2, which the controller drives high.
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
  UINTN  RegCfgIndex;

  RK806Init ();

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
  /* io mux */
  MmioWrite32 (
    NS_CRU_BASE + CRU_CLKSEL_CON78,
    (((0x3 << 12) | (0x3f << 6)) << 16) | (0x0 << 12) | (0x3f << 6)
    );
  #define FSPI_M1
 #if defined (FSPI_M0)
  /*FSPI M0*/
  BUS_IOC->GPIO2A_IOMUX_SEL_L = ((0xF << 0) << 16) | (2 << 0);   // FSPI_CLK_M0
  BUS_IOC->GPIO2D_IOMUX_SEL_L = (0xFFFFUL << 16) | (0x2222);     // FSPI_D0_M0,FSPI_D1_M0,FSPI_D2_M0,FSPI_D3_M0
  BUS_IOC->GPIO2D_IOMUX_SEL_H = ((0xF << 8) << 16) | (0x2 << 8); // FSPI_CS0N_M0
 #elif defined (FSPI_M1)
  /*FSPI M1*/
  BUS_IOC->GPIO2A_IOMUX_SEL_H = (0xFF00UL << 16) | (0x3300); // FSPI_D0_M1,FSPI_D1_M1
  BUS_IOC->GPIO2B_IOMUX_SEL_L = (0xF0FFUL << 16) | (0x3033); // FSPI_D2_M1,FSPI_D3_M1,FSPI_CLK_M1
  BUS_IOC->GPIO2B_IOMUX_SEL_H = (0xF << 16) | (0x3);         // FSPI_CS0N_M1
 #else
  /*FSPI M2*/
  BUS_IOC->GPIO3A_IOMUX_SEL_L = (0xFFFFUL << 16) | (0x5555); // [FSPI_D0_M2-FSPI_D3_M2]
  BUS_IOC->GPIO3A_IOMUX_SEL_H = (0xF0UL << 16) | (0x50);     // FSPI_CLK_M2
  BUS_IOC->GPIO3C_IOMUX_SEL_H = (0xF << 16) | (0x2);         // FSPI_CS0_M2
 #endif
}

VOID
EFIAPI
GmacIomux (
  IN UINT32  Id
  )
{
  switch (Id) {
    case 0:
      /* gmac0 iomux: rgmii_bus, rgmii_clk, tx_bus2, rx_bus2, miim */
      BUS_IOC->GPIO2A_IOMUX_SEL_H = (0xFF00UL << 16) | 0x1100; // A6,A7
      BUS_IOC->GPIO2B_IOMUX_SEL_L = (0xFFFFUL << 16) | 0x1111; // B0-B3
      BUS_IOC->GPIO2B_IOMUX_SEL_H = (0xFF00UL << 16) | 0x1100; // B6,B7
      BUS_IOC->GPIO2C_IOMUX_SEL_L = (0x0FFFUL << 16) | 0x0111; // C0-C2
      BUS_IOC->GPIO4C_IOMUX_SEL_L = (0x0F00UL << 16) | 0x0100; // C2
      BUS_IOC->GPIO4C_IOMUX_SEL_H = (0x00FFUL << 16) | 0x0011; // C4,C5

      /* phy0 reset */
      GpioPinSetDirection (2, GPIO_PIN_PC4, GPIO_PIN_OUTPUT);
      break;
    case 1:
      /* gmac1 iomux: rgmii_bus, rgmii_clk, tx_bus2, rx_bus2, miim */
      BUS_IOC->GPIO3A_IOMUX_SEL_L = (0xFFFFUL << 16) | 0x1111; // A0-A3
      BUS_IOC->GPIO3A_IOMUX_SEL_H = (0xF0FFUL << 16) | 0x1011; // A4,A5,A7
      BUS_IOC->GPIO3B_IOMUX_SEL_L = (0xF0FFUL << 16) | 0x1011; // B0,B1,B3
      BUS_IOC->GPIO3B_IOMUX_SEL_H = (0x00FFUL << 16) | 0x0011; // B4,B5
      BUS_IOC->GPIO3C_IOMUX_SEL_L = (0xFF00UL << 16) | 0x1100; // C2,C3

      /* phy1 reset */
      GpioPinSetDirection (3, GPIO_PIN_PB7, GPIO_PIN_OUTPUT);
      break;
    default:
      break;
  }
}

VOID
EFIAPI
GmacIoPhyReset (
  UINT32   Id,
  BOOLEAN  Enable
  )
{
  switch (Id) {
    case 0:
      /* phy0 reset, active low */
      GpioPinWrite (2, GPIO_PIN_PC4, !Enable);
      break;
    case 1:
      /* phy1 reset, active low */
      GpioPinWrite (3, GPIO_PIN_PB7, !Enable);
      break;
    default:
      break;
  }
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
      GpioPinSetFunction (1, GPIO_PIN_PA3, 9); // i2c4_scl_m3
      GpioPinSetFunction (1, GPIO_PIN_PA2, 9); // i2c4_sda_m3
      break;
    case 5:
      /* touch controller of a screen on DSI1 */
      GpioPinSetFunction (4, GPIO_PIN_PA6, 9); // i2c5_scl_m2
      GpioPinSetFunction (4, GPIO_PIN_PA7, 9); // i2c5_sda_m2
      break;
    case 6:
      /* touch controller of a screen on DSI0 */
      GpioPinSetFunction (4, GPIO_PIN_PB1, 9); // i2c6_scl_m3
      GpioPinSetFunction (4, GPIO_PIN_PB0, 9); // i2c6_sda_m3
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

  /*
   * vcc5v0_host (USB-A ports and the onboard hub) is always on.
   * Only the USB-C VBUS switch is GPIO controlled; the port is a
   * power source only.
   */
  GpioPinWrite (2, GPIO_PIN_PC3, TRUE);
  GpioPinSetDirection (2, GPIO_PIN_PC3, GPIO_PIN_OUTPUT);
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

/*
 * The 3.3 V supplies of all three slots are always on, so only PERST#
 * and W_DISABLE# are handled here.
 */
VOID
EFIAPI
PcieIoInit (
  UINT32  Segment
  )
{
  switch (Segment) {
    case PCIE_SEGMENT_PCIE30X4: // M.2 M-key
      GpioPinSetDirection (0, GPIO_PIN_PD0, GPIO_PIN_OUTPUT);
      break;
    case PCIE_SEGMENT_PCIE20L0: // M.2 E-key
      GpioPinSetDirection (4, GPIO_PIN_PA5, GPIO_PIN_OUTPUT);
      /* W_DISABLE# high: radio on */
      GpioPinWrite (0, GPIO_PIN_PC4, TRUE);
      GpioPinSetDirection (0, GPIO_PIN_PC4, GPIO_PIN_OUTPUT);
      break;
    case PCIE_SEGMENT_PCIE20L2: // mini PCIe
      GpioPinSetDirection (3, GPIO_PIN_PD1, GPIO_PIN_OUTPUT);
      /* W_DISABLE# high: radio on */
      GpioPinWrite (3, GPIO_PIN_PC1, TRUE);
      GpioPinSetDirection (3, GPIO_PIN_PC1, GPIO_PIN_OUTPUT);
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
  /* No switchable slot power */
}

/*
 * The common code holds PERST# for 100 ms. Under Linux the M.2 NVMe
 * (SSSTC CL1-3D128-HP) stayed in LTSSM Detect until PERST# was held for
 * 500 ms (rockchip,perst-inactive-ms = <500>), so the M.2 M-key slot gets
 * another 400 ms here, before the common code starts LTSSM and waits its
 * 100 ms. Boot takes 0.4 s longer, with or without a drive in the slot.
 */
#define PCIE30X4_PERST_EXTRA_US  400000

VOID
EFIAPI
PciePeReset (
  UINT32   Segment,
  BOOLEAN  Enable
  )
{
  switch (Segment) {
    case PCIE_SEGMENT_PCIE30X4:
      GpioPinWrite (0, GPIO_PIN_PD0, !Enable);
      if (Enable) {
        MicroSecondDelay (PCIE30X4_PERST_EXTRA_US);
      }
      break;
    case PCIE_SEGMENT_PCIE20L0:
      GpioPinWrite (4, GPIO_PIN_PA5, !Enable);
      break;
    case PCIE_SEGMENT_PCIE20L2:
      GpioPinWrite (3, GPIO_PIN_PD1, !Enable);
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
      GpioPinSetFunction (1, GPIO_PIN_PD2, 0);
      GpioPinWrite (1, GPIO_PIN_PD2, TRUE);
      GpioPinSetDirection (1, GPIO_PIN_PD2, GPIO_PIN_OUTPUT);
      break;
    case 1:
      GpioPinSetFunction (3, GPIO_PIN_PC4, 5); // hdmim2_tx1_cec
      GpioPinSetPull (3, GPIO_PIN_PC4, GPIO_PIN_PULL_NONE);
      GpioPinSetFunction (1, GPIO_PIN_PA6, 5); // hdmim0_tx1_hpd
      GpioPinSetPull (1, GPIO_PIN_PA6, GPIO_PIN_PULL_NONE);
      GpioPinSetFunction (3, GPIO_PIN_PC6, 5); // hdmim1_tx1_scl
      GpioPinSetPull (3, GPIO_PIN_PC6, GPIO_PIN_PULL_NONE);
      GpioPinSetFunction (3, GPIO_PIN_PC5, 5); // hdmim1_tx1_sda
      GpioPinSetPull (3, GPIO_PIN_PC5, GPIO_PIN_PULL_NONE);
      /* FRL enable is active low: drive high for TMDS, as Linux does */
      GpioPinSetFunction (1, GPIO_PIN_PD3, 0);
      GpioPinWrite (1, GPIO_PIN_PD3, TRUE);
      GpioPinSetDirection (1, GPIO_PIN_PD3, GPIO_PIN_OUTPUT);
      break;
  }
}

PWM_DATA  pwm_data = {
  .ControllerID = PWM_CONTROLLER2,
  .ChannelID    = PWM_CHANNEL3,
  .PeriodNs     = 50000,
  .DutyNs       = 50000,
  .Polarity     = FALSE,
}; // PWM11

VOID
EFIAPI
PwmFanIoSetup (
  VOID
  )
{
  GpioPinSetFunction (3, GPIO_PIN_PD5, 0xB); // pwm11_ir_m3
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
  /* Blue status LED, active high */
  GpioPinWrite (0, GPIO_PIN_PA0, FALSE);
  GpioPinSetDirection (0, GPIO_PIN_PA0, GPIO_PIN_OUTPUT);
}

VOID
EFIAPI
PlatformSetStatusLed (
  IN BOOLEAN  Enable
  )
{
  GpioPinWrite (0, GPIO_PIN_PA0, Enable);
}

CONST EFI_GUID *
EFIAPI
PlatformGetDtbFileGuid (
  IN UINT32  CompatMode
  )
{
  STATIC CONST EFI_GUID  MainlineDtbFileGuid = {
    // DeviceTree/Mainline.inf
    0x84492e97, 0xa10f, 0x49a7, { 0x85, 0xe9, 0x02, 0x5d, 0x19, 0x66, 0xb3, 0x43 }
  };

  switch (CompatMode) {
    case FDT_COMPAT_MODE_MAINLINE:
      return &MainlineDtbFileGuid;
  }

  return NULL;
}

/*
 * PcdAudioAmpEnableMask bits on this board (rk3588-lckfb-tspi-4m DT,
 * es8388-sound spk-con-gpio and hp-con-gpio, both active high):
 *
 *   BIT0  speaker amplifier, GPIO4_PB2. Also CAN1 RX: never set it on a
 *         board that uses CAN1 (a driven pin fights the transceiver).
 *   BIT1  headphone amplifier, GPIO1_PD5. Also on the EC20 headset line.
 *
 * Whether the pins reach the amplifiers depends on the board's amplifier
 * jumper: Linux needed it on the GPIO side for the speakers. Linux
 * switches the two with the jack; set here, both stay on for the whole
 * session (speakers keep playing with headphones in). Default 0, the
 * pins are not touched.
 */
#define TSPI4M_AMP_SPEAKER    BIT0
#define TSPI4M_AMP_HEADPHONE  BIT1

STATIC
VOID
AudioAmpInit (
  VOID
  )
{
  UINT8  Mask;

  Mask = FixedPcdGet8 (PcdAudioAmpEnableMask);
  if ((Mask & TSPI4M_AMP_SPEAKER) != 0) {
    GpioPinSetFunction (4, GPIO_PIN_PB2, 0);
    GpioPinWrite (4, GPIO_PIN_PB2, TRUE);
    GpioPinSetDirection (4, GPIO_PIN_PB2, GPIO_PIN_OUTPUT);
  }

  if ((Mask & TSPI4M_AMP_HEADPHONE) != 0) {
    GpioPinSetFunction (1, GPIO_PIN_PD5, 0);
    GpioPinWrite (1, GPIO_PIN_PD5, TRUE);
    GpioPinSetDirection (1, GPIO_PIN_PD5, GPIO_PIN_OUTPUT);
  }
}

//
// HDMI IN (rk3588-lckfb-tspi-4m-hdmi-rx.dtsi of the LCKFB 6.1 kernel):
// hdmim0_rx_cec GPIO4_B5, hdmim1_rx_scl/sda GPIO3_D2/D3 (Schmitt),
// hdmim1_rx_hpdin GPIO3_D4, all function 5; 5V detect GPIO2_C5, a GPIO
// input with pull-up, low with a source attached. hdmim1_rx_cec would be
// GPIO3_D1, which resets the mini-PCIe slot here: leave it alone.
//
#define HDMIRX_GPIO3D_SMT  0xFD5FA23CU

STATIC
VOID
HdmiRxIomux (
  VOID
  )
{
  if (!FixedPcdGetBool (PcdHdmiRxSupported)) {
    return;
  }

  GpioPinSetFunction (4, GPIO_PIN_PB5, 5); // hdmim0_rx_cec
  GpioPinSetPull (4, GPIO_PIN_PB5, GPIO_PIN_PULL_NONE);
  GpioPinSetFunction (3, GPIO_PIN_PD2, 5); // hdmim1_rx_scl
  GpioPinSetPull (3, GPIO_PIN_PD2, GPIO_PIN_PULL_NONE);
  GpioPinSetFunction (3, GPIO_PIN_PD3, 5); // hdmim1_rx_sda
  GpioPinSetPull (3, GPIO_PIN_PD3, GPIO_PIN_PULL_NONE);
  //
  // Schmitt inputs on SCL/SDA (pcfg_pull_none_smt): VCCIO3_5_IOC
  // GPIO3D_SMT, one bit per pin (pinctrl-rockchip.c rk3588_smt_regs).
  //
  MmioWrite32 (HDMIRX_GPIO3D_SMT, ((BIT2 | BIT3) << 16) | BIT2 | BIT3);
  GpioPinSetFunction (3, GPIO_PIN_PD4, 5); // hdmim1_rx_hpdin
  GpioPinSetPull (3, GPIO_PIN_PD4, GPIO_PIN_PULL_NONE);

  GpioPinSetFunction (2, GPIO_PIN_PC5, 0); // hdmirx_det
  GpioPinSetPull (2, GPIO_PIN_PC5, GPIO_PIN_PULL_UP);
  GpioPinSetDirection (2, GPIO_PIN_PC5, GPIO_PIN_INPUT);
}

/* Tspi4mDsiPanel.c */
VOID
EFIAPI
AttachTspi4mDsiPanels (
  VOID
  );

VOID
EFIAPI
PlatformEarlyInit (
  VOID
  )
{
  GpioPinSetFunction (0, GPIO_PIN_PB2, 0); // jdet
  AudioAmpInit ();
  HdmiRxIomux ();
  AttachTspi4mDsiPanels ();
}
