/** @file
 *
 *  The Sige7's two LEDs for the OS: woa-rockchip rkled (RKCP1ED0).
 *
 *  rk3588-armsom-sige7.dts leds: led-0 green, GPIO0_B7, active high,
 *  heartbeat; led-1 red, GPIO4_C5, active high, no trigger. The firmware
 *  drives the green one during boot (PlatformSetStatusLed).
 *
 *  _DSD, one entry per GpioIo in _CRS, in order (rkled README):
 *    rockchip,led-active-low   1 = on when the pin is low
 *    rockchip,led-trigger      0 off, 1 on, 2 heartbeat, 3 disk activity
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

  Device (LEDS) {
    Name (_HID, "RKCP1ED0")
    Name (_UID, 0)
    Name (_CRS, ResourceTemplate () {
      GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
              "\\_SB.GPI0", 0, ResourceConsumer, ,) { GPIO_PIN_PB7 }
      GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
              "\\_SB.GPI4", 0, ResourceConsumer, ,) { GPIO_PIN_PC5 }
    })
    Name (_DSD, Package () {
      ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
      Package () {
        Package () { "rockchip,led-active-low", Package () { 0, 0 } },
        Package () { "rockchip,led-trigger", Package () { 2, 0 } },
      }
    })
    Method (_STA) { Return (0xF) }
  }
