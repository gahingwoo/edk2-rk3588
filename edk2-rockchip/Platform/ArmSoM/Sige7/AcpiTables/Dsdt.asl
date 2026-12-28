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

// ES8316 on I2C7, jack detect GPIO1_D5 (rk3588-armsom-sige7.dts)
#define BOARD_AUDIO_CODEC_HID "ESSX8316"
#define BOARD_CODEC_I2C "\\_SB.I2C7"
#define BOARD_CODEC_I2C_ADDR 0x11
#define BOARD_CODEC_GPIO "\\_SB.GPI1"
#define BOARD_CODEC_GPIO_PIN GPIO_PIN_PD5

// USB3 OTG0 (XHC0) is the USB-C port, which can lose USB 3 to 4-lane
// DisplayPort: XHC0 gets a _STA that AcpiPlatformDxe can clear.
#define BOARD_XHC0_USBC_DP

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "RKCP  ", "RK3588  ", 2)
{
  Scope (\_SB_)
  {
    include ("DsdtCommon.asl")

    include ("Cpu.asl")

    // PCI0 M.2 NVMe, PCI2 and PCI4 the two RTL8125, PCI3 Wi-Fi
    include ("Pcie.asl")
    include ("Sata.asl")
    include ("Emmc.asl")
    include ("Sdhc.asl")
    include ("Dma.asl")
    // No GMAC: both Ethernet ports are on PCIe
    include ("Gpio.asl")
    include ("I2c.asl")
    include ("Uart.asl")

    include ("I2s.asl")

#if FixedPcdGetBool (PcdHdmiAudioPreset)
    // i2s5_8ch, the HDMI0 audio interface (hdmi0_sound)
    include ("I2sHdmi0.asl")
#endif

    // XHC0 USB-C, XHC1 and EHC1/OHC1 the USB-A ports. No XHC2: its PHY is
    // the Wi-Fi module's PCIe lane.
    include ("Usb2Host.asl")
    include ("Usb3Host0.asl")
    include ("Usb3Host1.asl")
    include ("Thermal.asl")
    include ("Leds.asl")
    include ("Bluetooth.asl")

    Scope (I2C7) {
      include ("Es8388.asl")
    }

    //
    // The USB-C port controller, FUSB302 at 0x22 on I2C4, for
    // woa-rockchip's rkusbcpd (RKCP0302). Mainline Linux does not describe
    // the port; the pins are from ArmSoM's 6.1 kernel
    // (rk3588-armsom-sige7.dts, usbc0, vbus5v0_typec, usbdp_phy0): INT_N
    // GPIO3_B4, VBUS switch GPIO2_B6, SBU1/SBU2 bias GPIO4_A6 and GPIO4_A7.
    // Keep the three GpioIo in this order, the driver takes them as VBUS,
    // SBU1, SBU2. There only with "USB-C DisplayPort" on: AcpiPlatformDxe
    // sets _STA to 0 otherwise.
    //
    Scope (I2C4) {
      Device (PDC0) {
        Name (_HID, "RKCP0302")
        Name (_UID, 0)
        Name (_STA, 0xF)
        Name (_CRS, ResourceTemplate () {
          I2cSerialBusV2 (0x0022, ControllerInitiated, 400000,
                          AddressingMode7Bit, "\\_SB.I2C4",
                          0x00, ResourceConsumer, , Exclusive,)
          GpioInt (Edge, ActiveLow, Exclusive, PullUp, 0, "\\_SB.GPI3") { GPIO_PIN_PB4 }
          GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly, "\\_SB.GPI2") { GPIO_PIN_PB6 }
          GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly, "\\_SB.GPI4") { GPIO_PIN_PA6 }
          GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly, "\\_SB.GPI4") { GPIO_PIN_PA7 }
        })
      }
    }
  }
}
