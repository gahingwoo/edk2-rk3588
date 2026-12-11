/** @file
 *
 *  The TaishanPi 4M's status LED for the OS: woa-rk3576 rkled (RKCP1ED0).
 *
 *  rk3588-lckfb-tspi-4m.dts leds/led-0: blue, GPIO0_A0, active high,
 *  linux,default-trigger = "heartbeat". The firmware drives the same pin
 *  during boot (PlatformSetStatusLed); the driver takes it over.
 *
 *  _DSD, one entry per GpioIo in _CRS, in order (rkled README):
 *    rockchip,led-active-low   1 = on when the pin is low
 *    rockchip,led-trigger      0 off, 1 on, 2 heartbeat, 3 disk activity
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

  Device (LEDS) {
    Name (_HID, "RKCP1ED0")
    Name (_UID, 0)
    Name (_CRS, ResourceTemplate () {
      GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
              "\\_SB.GPI0", 0, ResourceConsumer, ,) { GPIO_PIN_PA0 }
    })
    Name (_DSD, Package () {
      ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
      Package () {
        Package () { "rockchip,led-active-low", Package () { 0 } },
        Package () { "rockchip,led-trigger", Package () { 2 } },
      }
    })
    Method (_STA) { Return (0xF) }
  }
