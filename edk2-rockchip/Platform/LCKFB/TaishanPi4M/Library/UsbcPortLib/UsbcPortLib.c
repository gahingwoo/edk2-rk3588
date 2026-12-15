/** @file
 *
 *  TaishanPi 4M USB-C port (USBDP PHY0, DRD0) for UsbDpPhyDxe.
 *
 *  From the schematic (SCH 2026-11-24, page "DP + OTG POWER") and the
 *  board DTS (rk3588-lckfb-tspi-4m.dts, usb-typec@22 and usbdp_phy0):
 *
 *    FUSB302BMPX U57 at 0x22 on I2C1 (M2: GPIO0_D4 SCL, GPIO0_D5 SDA), next
 *      to the RK8602 vdd_npu_s0 at 0x42; INT_N (CC_INT_L) on GPIO1_C4, not
 *      used (polled).
 *    VBUS: LPW5209 2 A limiter U58 from VCC5V0_SYS, enable
 *      TYPE_C_PWR_EN = GPIO2_C3 (vbus5v0_typec, typec_vbus_en).
 *    SBU1/SBU2 to DP0_AUXP/N through 100 nF, biased by TYPEC0_SBU1_DC =
 *      GPIO4_A0 and TYPEC0_SBU2_DC = GPIO4_A1 through 100 kOhm
 *      (sbu1-dc-gpios, sbu2-dc-gpios).
 *    All four SuperSpeed pairs to the receptacle (TYPEC0_SSRX1/2, SSTX1/2).
 *
 *  The FUSB302's VCONN pins could not be read from the schematic text; the
 *  chip limits VCONN current itself, so VCONN is offered.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include <Library/GpioLib.h>
#include <Library/PcdLib.h>
#include <Library/RockchipPlatformLib.h>
#include <Library/UsbcPortLib.h>
#include <Soc.h>

#define TSPI4M_TYPEC_VBUS_BANK  2
#define TSPI4M_TYPEC_VBUS_PIN   GPIO_PIN_PC3
#define TSPI4M_SBU_BANK         4
#define TSPI4M_SBU1_DC_PIN      GPIO_PIN_PA0
#define TSPI4M_SBU2_DC_PIN      GPIO_PIN_PA1

STATIC
VOID
EFIAPI
Tspi4mUsbcInit (
  VOID
  )
{
  I2cIomux (1);

  GpioPinSetFunction (TSPI4M_SBU_BANK, TSPI4M_SBU1_DC_PIN, 0);
  GpioPinSetFunction (TSPI4M_SBU_BANK, TSPI4M_SBU2_DC_PIN, 0);
  GpioPinWrite (TSPI4M_SBU_BANK, TSPI4M_SBU1_DC_PIN, FALSE);
  GpioPinWrite (TSPI4M_SBU_BANK, TSPI4M_SBU2_DC_PIN, FALSE);
  GpioPinSetDirection (TSPI4M_SBU_BANK, TSPI4M_SBU1_DC_PIN, GPIO_PIN_OUTPUT);
  GpioPinSetDirection (TSPI4M_SBU_BANK, TSPI4M_SBU2_DC_PIN, GPIO_PIN_OUTPUT);

  GpioPinSetFunction (TSPI4M_TYPEC_VBUS_BANK, TSPI4M_TYPEC_VBUS_PIN, 0);
}

STATIC
VOID
EFIAPI
Tspi4mUsbcVbusSet (
  IN BOOLEAN  On
  )
{
  GpioPinWrite (TSPI4M_TYPEC_VBUS_BANK, TSPI4M_TYPEC_VBUS_PIN, On);
  GpioPinSetDirection (TSPI4M_TYPEC_VBUS_BANK, TSPI4M_TYPEC_VBUS_PIN, GPIO_PIN_OUTPUT);
}

STATIC
BOOLEAN
EFIAPI
Tspi4mUsbcVbusGet (
  VOID
  )
{
  return GpioPinReadActual (TSPI4M_TYPEC_VBUS_BANK, TSPI4M_TYPEC_VBUS_PIN);
}

STATIC
VOID
EFIAPI
Tspi4mUsbcSbuSet (
  IN BOOLEAN  Sbu1,
  IN BOOLEAN  Sbu2
  )
{
  GpioPinWrite (TSPI4M_SBU_BANK, TSPI4M_SBU1_DC_PIN, Sbu1);
  GpioPinWrite (TSPI4M_SBU_BANK, TSPI4M_SBU2_DC_PIN, Sbu2);
}

STATIC USBC_PORT  mTspi4mUsbc = {
  {
    0,                  // I2cBase, I2C_BASE (1), set below
    0,                  // ClkHz: PcdI2cClockFrequency (clk_i2c1, 200 MHz GPLL divider)
    0,                  // no CRU mux to switch
    0,
    0,
    "TSPI-4M USB-C",
    1500,               // the 2 A limiter, with margin
    TRUE                // VCONN offered
  },
  Tspi4mUsbcInit,
  Tspi4mUsbcVbusSet,
  Tspi4mUsbcVbusGet,
  Tspi4mUsbcSbuSet
};

CONST USBC_PORT *
EFIAPI
UsbcPortGet (
  IN UINT32  UsbDpPhyId
  )
{
  if (UsbDpPhyId != 0) {
    return NULL;
  }

  mTspi4mUsbc.Fusb302.I2cBase = I2C_BASE (1);
  mTspi4mUsbc.Fusb302.ClkHz   = FixedPcdGet32 (PcdI2cClockFrequency);
  return &mTspi4mUsbc;
}
