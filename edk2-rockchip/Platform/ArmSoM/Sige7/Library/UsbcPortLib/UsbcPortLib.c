/** @file
 *
 *  Sige7 USB-C port (USBDP PHY0, DRD0) for UsbDpPhyDxe. Board V1.1; on V1.0
 *  the receptacle is on another PHY.
 *
 *  Mainline Linux does not describe the port. From ArmSoM's 6.1 kernel
 *  (ArmSoM/rockchip-kernel, linux-6.1-stan-rkr6.1, rk3588-armsom-sige7.dts):
 *
 *    usbc0: FUSB302 at 0x22 on I2C4 (M1: GPIO2_B5 SCL, GPIO2_B4 SDA), INT_N
 *      on GPIO3_B4, not used (polled).
 *    vbus5v0_typec: 5 V VBUS switch, enable GPIO2_B6, active high.
 *    usbdp_phy0: sbu1-dc-gpios GPIO4_A6, sbu2-dc-gpios GPIO4_A7.
 *
 *  Not known without a schematic: the VBUS switch's current limit (so the
 *  USB 3 default of 900 mA is offered) and whether the FUSB302's VCONN pins
 *  have a supply (so none is offered).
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

#define SIGE7_TYPEC_VBUS_BANK  2
#define SIGE7_TYPEC_VBUS_PIN   GPIO_PIN_PB6
#define SIGE7_SBU_BANK         4
#define SIGE7_SBU1_DC_PIN      GPIO_PIN_PA6
#define SIGE7_SBU2_DC_PIN      GPIO_PIN_PA7

STATIC
VOID
EFIAPI
Sige7UsbcInit (
  VOID
  )
{
  I2cIomux (4);

  GpioPinSetFunction (SIGE7_SBU_BANK, SIGE7_SBU1_DC_PIN, 0);
  GpioPinSetFunction (SIGE7_SBU_BANK, SIGE7_SBU2_DC_PIN, 0);
  GpioPinWrite (SIGE7_SBU_BANK, SIGE7_SBU1_DC_PIN, FALSE);
  GpioPinWrite (SIGE7_SBU_BANK, SIGE7_SBU2_DC_PIN, FALSE);
  GpioPinSetDirection (SIGE7_SBU_BANK, SIGE7_SBU1_DC_PIN, GPIO_PIN_OUTPUT);
  GpioPinSetDirection (SIGE7_SBU_BANK, SIGE7_SBU2_DC_PIN, GPIO_PIN_OUTPUT);

  GpioPinSetFunction (SIGE7_TYPEC_VBUS_BANK, SIGE7_TYPEC_VBUS_PIN, 0);
}

STATIC
VOID
EFIAPI
Sige7UsbcVbusSet (
  IN BOOLEAN  On
  )
{
  GpioPinWrite (SIGE7_TYPEC_VBUS_BANK, SIGE7_TYPEC_VBUS_PIN, On);
  GpioPinSetDirection (SIGE7_TYPEC_VBUS_BANK, SIGE7_TYPEC_VBUS_PIN, GPIO_PIN_OUTPUT);
}

STATIC
BOOLEAN
EFIAPI
Sige7UsbcVbusGet (
  VOID
  )
{
  return GpioPinReadActual (SIGE7_TYPEC_VBUS_BANK, SIGE7_TYPEC_VBUS_PIN);
}

STATIC
VOID
EFIAPI
Sige7UsbcSbuSet (
  IN BOOLEAN  Sbu1,
  IN BOOLEAN  Sbu2
  )
{
  GpioPinWrite (SIGE7_SBU_BANK, SIGE7_SBU1_DC_PIN, Sbu1);
  GpioPinWrite (SIGE7_SBU_BANK, SIGE7_SBU2_DC_PIN, Sbu2);
}

STATIC USBC_PORT  mSige7Usbc = {
  {
    0,                  // I2cBase, I2C_BASE (4), set below
    0,                  // ClkHz: PcdI2cClockFrequency (clk_i2c4, 200 MHz GPLL divider)
    0,                  // no CRU mux to switch
    0,
    0,
    "Sige7 USB-C",
    900,                // the switch's limit is not known
    FALSE               // VCONN supply not known
  },
  Sige7UsbcInit,
  Sige7UsbcVbusSet,
  Sige7UsbcVbusGet,
  Sige7UsbcSbuSet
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

  mSige7Usbc.Fusb302.I2cBase = I2C_BASE (4);
  mSige7Usbc.Fusb302.ClkHz   = FixedPcdGet32 (PcdI2cClockFrequency);
  return &mSige7Usbc;
}
