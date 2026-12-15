/** @file
 *
 *  Differentiated System Definition Table (DSDT)
 *
 *  Copyright (c) 2020, Pete Batard <pete@akeo.ie>
 *  Copyright (c) 2018-2020, Andrey Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) Microsoft Corporation. All rights reserved.
 *  Copyright (c) 2021, ARM Limited. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include "AcpiTables.h"

#define BOARD_I2S0_TPLG "i2s-jack"

#define BOARD_AUDIO_CODEC_HID "ESSX8388"
#define BOARD_CODEC_I2C "\\_SB.I2C4"
#define BOARD_CODEC_I2C_ADDR 0x11
#define BOARD_CODEC_GPIO "\\_SB.GPI0"
#define BOARD_CODEC_GPIO_PIN GPIO_PIN_PB2

// Recovery key (adc-keys of rk3588-lckfb-tspi-4m.dts: SARADC channel 1,
// keyup 1800000 uV, press 17000 uV, KEY_VENDOR). Held at power-on the
// firmware still enters MaskROM with it (PlatformLib). Under Windows it is
// the power button (Generic Desktop System Power Down, the usage rk806pwrkey
// reports), as on the TaishanPi 3M: the PMIC's PWRON key has no Windows
// driver on RK3588 yet (RK806 is on SPI2 here).
#define BOARD_SARADC_KEYS_CHANNEL    1
#define BOARD_SARADC_KEYS_KEYUP_UV   1800000
#define BOARD_SARADC_KEYS_PRESS_UV   17000
#define BOARD_SARADC_KEYS_CODE       0x168
#define BOARD_SARADC_KEYS_HID_USAGE  0x00010081

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "RKCP  ", "RK3588  ", 2)
{
  Scope (\_SB_)
  {
    include ("DsdtCommon.asl")

    include ("Cpu.asl")

    include ("Pcie.asl")
    include ("Sata.asl")
    include ("Emmc.asl")
    include ("Sdhc.asl")
    include ("Dma.asl")
    include ("Gmac0.asl")
    include ("Gmac1.asl")
    include ("Gpio.asl")
    include ("I2c.asl")
    include ("Uart.asl")
    // include ("Spi.asl")

    include ("I2s.asl")

#if FixedPcdGetBool (PcdHdmiAudioPreset)
    // i2s5_8ch, the HDMI0 audio interface (hdmi0_sound).  Only with the
    // firmware's HDMI audio preset, which sets its clocks and the HDMI0
    // audio path; see I2sHdmi0.asl.
    include ("I2sHdmi0.asl")
    // i2s6_8ch, the HDMI1 audio interface (hdmi1_sound), the same for
    // HDMI1; see I2sHdmi1.asl.
    include ("I2sHdmi1.asl")
#endif

    include ("Gpu.asl")

    include ("Usb2Host.asl")
    include ("Usb3Host0.asl")
    include ("Usb3Host1.asl")
    include ("Usb3Host2.asl")
    include ("Saradc.asl")
    include ("Thermal.asl")
    include ("Leds.asl")

    Scope (I2C4) {
      include ("Es8388.asl")
    }
  }
}
