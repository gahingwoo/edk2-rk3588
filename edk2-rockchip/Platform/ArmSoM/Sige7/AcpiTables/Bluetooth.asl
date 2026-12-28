/** @file
 *
 *  Bluetooth of the AP6275P module (BCM43752, whose Bluetooth core
 *  identifies as BCM4362A2) on UART6, for woa-rockchip's bcm4345bt driver,
 *  which binds RKCP4362 and runs the UART itself.
 *
 *  From rk3588-armsom-sige7.dts: uart6m1 with CTS and RTS, shutdown-gpios
 *  GPIO3_A6, device-wakeup-gpios GPIO3_D5, both active high, max-speed
 *  1500000.  The pins and the 24 MHz UART clock are set by BluetoothInit in
 *  this board's RockchipPlatformLib.c.  The 32 kHz clock is the RTC's
 *  CLKOUT, which the HYM8563 drives from power-on.
 *
 *  Resources, in the order the driver takes them: the UART's registers, its
 *  interrupt (SPI 337 = GSIV 369), BT_REG_ON, BT_WAKE (host to module).
 *  Module to host (GPIO0_C5) is not declared: the driver does not let the
 *  module sleep.
 *
 *  Not run on a board.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

  Device (BTH0) {
    Name (_HID, "RKCP4362")
    Name (_UID, 0)
    Name (_CRS, ResourceTemplate () {
      Memory32Fixed (ReadWrite, 0xFEB90000, 0x100)
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 369 }
      GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
              "\\_SB.GPI3", 0, ResourceConsumer, ,) { GPIO_PIN_PA6 }
      GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
              "\\_SB.GPI3", 0, ResourceConsumer, ,) { GPIO_PIN_PD5 }
    })
    Name (_DSD, Package () {
      ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
      Package () {
        Package () { "compatible", "brcm,bcm43752" },
        Package () { "clock-frequency", 24000000 },
        Package () { "max-speed", 1500000 },
        Package () { "reg-shift", 2 },
        Package () { "reg-io-width", 4 },
      }
    })
    Method (_STA) { Return (0xF) }
  }
