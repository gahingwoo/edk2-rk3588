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
// The driver wants a key down in two polls in a row: at 2000 ms a press under
// 2 s never counts and one of 4 s always does, so that a tap on "the MaskROM
// key" does not switch the board off.
#define BOARD_SARADC_KEYS_CHANNEL    1
#define BOARD_SARADC_KEYS_KEYUP_UV   1800000
#define BOARD_SARADC_KEYS_PRESS_UV   17000
#define BOARD_SARADC_KEYS_CODE       0x168
#define BOARD_SARADC_KEYS_HID_USAGE  0x00010081
#define BOARD_SARADC_POLL_MS         2000

// HDMI IN (rk3588-lckfb-tspi-4m-hdmi-rx.dtsi of the LCKFB 6.1 kernel):
// 5V detect GPIO2_C5 active low; the vendor sets hpd-trigger-level = 1.
#define BOARD_HDMIRX_DET_GPIO   "\\_SB.GPI2"
#define BOARD_HDMIRX_DET_PIN    GPIO_PIN_PC5
#define BOARD_HDMIRX_HPD_LEVEL  1

// USB3 OTG0 (XHC0) is the USB-C port, which can lose USB 3 to 4-lane
// DisplayPort: XHC0 gets a _STA that AcpiPlatformDxe can clear.
#define BOARD_XHC0_USBC_DP

// Thermal.asl is included below, not by DsdtCommon.asl
#define BOARD_THERMAL_ZONES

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

#if FixedPcdGetBool (PcdHdmiRxSupported)
    include ("HdmiRx.asl")
#endif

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

    //
    // The USB-C port controller, FUSB302BMPX U57 at 0x22 on I2C1 (next to
    // the RK8602 NPU regulator at 0x42), for woa-rockchip's rkusbcpd
    // (RKCP0302): PD, DisplayPort Alt Mode and hot-plug under Windows.
    // Pins as UsbcPortLib.c has them: INT_N (CC_INT_L) GPIO1_C4, the VBUS
    // switch TYPE_C_PWR_EN GPIO2_C3, the SBU1/SBU2 AUX bias GPIO4_A0 and
    // GPIO4_A1; keep the three GpioIo in this order, the driver takes them
    // as VBUS, SBU1, SBU2.
    //
    // There only with "USB-C DisplayPort" on: AcpiPlatformDxe sets _STA to
    // 0 otherwise. The firmware has no runtime part; the driver takes over
    // what UsbcDp.c leaves at ExitBootServices (a reset chip, or a PD
    // session with the alt mode entered, which it adopts with Soft_Reset).
    //
    Scope (I2C1) {
      Device (PDC0) {
        Name (_HID, "RKCP0302")
        Name (_UID, 0)
        Name (_STA, 0xF)
        Name (_CRS, ResourceTemplate () {
          I2cSerialBusV2 (0x0022, ControllerInitiated, 400000,
                          AddressingMode7Bit, "\\_SB.I2C1",
                          0x00, ResourceConsumer, , Exclusive,)
          GpioInt (Edge, ActiveLow, Exclusive, PullUp, 0, "\\_SB.GPI1") { GPIO_PIN_PC4 }
          GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly, "\\_SB.GPI2") { GPIO_PIN_PC3 }
          GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly, "\\_SB.GPI4") { GPIO_PIN_PA0 }
          GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly, "\\_SB.GPI4") { GPIO_PIN_PA1 }
        })
      }
    }

    //
    // Goodix GT9271/GT911, the touch controller of LCKFB's 800x1280 MIPI DSI
    // screen, one per DSI connector: DSI1 on I2C5 (INT GPIO4_B4, RST
    // GPIO4_A2), DSI0 on I2C6 (INT GPIO3_C0, RST GPIO1_A7).  For
    // woa-rockchip's gt9271 driver (RKCP9271), as on the TaishanPi 3M.
    //
    // Only the firmware knows whether a screen is attached, so each device
    // is hidden until TouchKeysDxe, having found the controller of the
    // screen the GOP draws on, patches its flag (TC5P or TC6P, "Name (x,
    // 0)", one ZeroOp turned into a OneOp) in the installed DSDT at
    // ReadyToBoot, and the address byte (TC5A or TC6A, 0x5D) if the
    // controller answered elsewhere.  Keep both as plain Names.
    //
    // The firmware's panel detection (Tspi4mDsiPanel.c) resets the chip so
    // that it latches 0x5d, leaves RST released and INT an input with the
    // SoC pull-up; nothing resets it after that.  Reset is not declared:
    // the GT9xx reset sequence also picks the address from the INT level,
    // and the Windows driver does not reset the chip.  Coordinates are the
    // panel's native portrait ones.
    //
    Scope (I2C5) {
      Device (TCH0) {
        Name (_HID, "RKCP9271")
        Name (_UID, 0)
        Name (TC5P, 0)
        Name (TC5A, 0x5D)
        //
        // How raw points map onto the panel's native portrait 800 x 1280,
        // with Linux's touchscreen property names and order (invert raw X
        // and/or Y, then exchange): the screen's GT9271 is configured
        // 1280 x 800 (LCKFB config 0x60, X2Y set) and, measured on the
        // board, picture-at-270 = (1279 - rawX, 799 - rawY), i.e. native =
        // (799 - rawY, rawX).  The gt9271 driver reads these (woa-rockchip
        // drivers/input/gt9271, dsd.c); TouchKeysDxe maps the same way.
        //
        Name (_DSD, Package () {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "touchscreen-size-x", 1280 },
            Package (2) { "touchscreen-size-y", 800 },
            Package (2) { "touchscreen-inverted-x", 0 },
            Package (2) { "touchscreen-inverted-y", 1 },
            Package (2) { "touchscreen-swapped-x-y", 1 },
          }
        })
        Method (_CRS, 0, Serialized) {
          Name (RBUF, ResourceTemplate () {
            I2cSerialBusV2 (0x005d, ControllerInitiated, 400000,
                            AddressingMode7Bit, "\\_SB.I2C5",
                            0x00, ResourceConsumer, TI2C, Exclusive,)
            GpioInt (Edge, ActiveLow, Exclusive, PullUp, 0, "\\_SB.GPI4") { GPIO_PIN_PB4 }
          })
          CreateWordField (RBUF, TI2C._ADR, TADR)
          Store (TC5A, TADR)
          Return (RBUF)
        }
        Method (_STA) {
          If (TC5P) {
            Return (0xf)
          }
          Return (0x0)
        }
      }
    }

    Scope (I2C6) {
      Device (TCH0) {
        Name (_HID, "RKCP9271")
        Name (_UID, 1)
        Name (TC6P, 0)
        Name (TC6A, 0x5D)
        //
        // How raw points map onto the panel's native portrait 800 x 1280,
        // with Linux's touchscreen property names and order (invert raw X
        // and/or Y, then exchange): the screen's GT9271 is configured
        // 1280 x 800 (LCKFB config 0x60, X2Y set) and, measured on the
        // board, picture-at-270 = (1279 - rawX, 799 - rawY), i.e. native =
        // (799 - rawY, rawX).  The gt9271 driver reads these (woa-rockchip
        // drivers/input/gt9271, dsd.c); TouchKeysDxe maps the same way.
        //
        Name (_DSD, Package () {
          ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
          Package () {
            Package (2) { "touchscreen-size-x", 1280 },
            Package (2) { "touchscreen-size-y", 800 },
            Package (2) { "touchscreen-inverted-x", 0 },
            Package (2) { "touchscreen-inverted-y", 1 },
            Package (2) { "touchscreen-swapped-x-y", 1 },
          }
        })
        Method (_CRS, 0, Serialized) {
          Name (RBUF, ResourceTemplate () {
            I2cSerialBusV2 (0x005d, ControllerInitiated, 400000,
                            AddressingMode7Bit, "\\_SB.I2C6",
                            0x00, ResourceConsumer, TI2C, Exclusive,)
            GpioInt (Edge, ActiveLow, Exclusive, PullUp, 0, "\\_SB.GPI3") { GPIO_PIN_PC0 }
          })
          CreateWordField (RBUF, TI2C._ADR, TADR)
          Store (TC6A, TADR)
          Return (RBUF)
        }
        Method (_STA) {
          If (TC6P) {
            Return (0xf)
          }
          Return (0x0)
        }
      }
    }
  }
}
