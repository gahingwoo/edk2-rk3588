/** @file
 *
 *  RK3588 SARADC, for the woa-rk3576 rk3xsaradc driver (ACPI\RKCP0ADC at
 *  0xFEC10000; the driver tells RK3588 from RK3576 by the register base).
 *
 *  Include inside Scope (\_SB). The board defines, before including it,
 *  any of:
 *
 *    BOARD_SARADC_KEYS_CHANNEL       adc-keys: io-channels = <&saradc N>
 *    BOARD_SARADC_KEYS_KEYUP_UV      keyup-threshold-microvolt
 *    BOARD_SARADC_KEYS_PRESS_UV      press-threshold-microvolt of each
 *                                    button, comma separated
 *    BOARD_SARADC_KEYS_CODE          linux,code of each button, same order
 *    BOARD_SARADC_KEYS_HID_USAGE     optional: HID usage per button,
 *                                    page << 16 | id (0 = from the code)
 *    BOARD_SARADC_VREF_UV            optional, 1800000
 *
 *  The _DSD names are the ones of edk2-rk3576 Saradc.asl and the driver's
 *  README.
 *
 *  Registers and interrupt: rk3588-base.dtsi adc@fec10000 (reg 0xfec10000
 *  0x10000, GIC_SPI 398 level high = GSIV 430). The driver polls; the
 *  interrupt is declared because it is the device's.
 *
 *  Clock: SaradcLib's constructor sets CLK_SARADC to 1 MHz on every boot
 *  (PlatformLib reads the recovery key with it), the rate Linux sets.
 *
 *  RSTC: SRST_P_SARADC, the reset Linux and edk2's SaradcLib do before each
 *  conversion of this v2 SARADC. CRU 0xFD7C0000, SOFTRST_CON11 (0xA2C) bit
 *  14 (rst-rk3588.c RK3588_CRU_RESET_OFFSET(SRST_P_SARADC, 11, 14)),
 *  written with its write-enable bit so no other bit moves.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef BOARD_SARADC_VREF_UV
#define BOARD_SARADC_VREF_UV          1800000
#endif
#ifndef BOARD_SARADC_POLL_MS
#define BOARD_SARADC_POLL_MS          100     // 20 to 2000; a key needs two polls
#endif

  Device (ADC0) {
    Name (_HID, "RKCP0ADC")
    Name (_UID, 0)
    Name (_CCA, 0)

    Name (_CRS, ResourceTemplate () {
      Memory32Fixed (ReadWrite, 0xFEC10000, 0x10000)
      Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 430 }
    })

    Name (_DSD, Package () {
      ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
      Package () {
        Package () { "rockchip,vref-microvolt", BOARD_SARADC_VREF_UV },
        Package () { "rockchip,poll-interval-ms", BOARD_SARADC_POLL_MS },
#ifdef BOARD_SARADC_KEYS_CHANNEL
        Package () { "rockchip,adc-keys-channel", BOARD_SARADC_KEYS_CHANNEL },
        Package () { "rockchip,adc-keys-keyup-microvolt", BOARD_SARADC_KEYS_KEYUP_UV },
        Package () { "rockchip,adc-keys-press-microvolt", Package () { BOARD_SARADC_KEYS_PRESS_UV } },
        Package () { "rockchip,adc-keys-code", Package () { BOARD_SARADC_KEYS_CODE } },
#ifdef BOARD_SARADC_KEYS_HID_USAGE
        Package () { "rockchip,adc-keys-hid-usage", Package () { BOARD_SARADC_KEYS_HID_USAGE } },
#endif
#endif
      }
    })

    // CRU SOFTRST_CON11 only: one register, nothing else of the CRU.
    OperationRegion (ADRS, SystemMemory, 0xFD7C0A2C, 4)
    Field (ADRS, DWordAcc, NoLock, WriteAsZeros) {
      SRST, 32,     // [31:16] write enable, [14] presetn_saradc
    }

    // Assert and release SRST_P_SARADC. Linux holds it 10-20 us.
    Method (RSTC, 0, Serialized) {
      SRST = 0x40004000
      Stall (20)
      SRST = 0x40000000
      Stall (5)
    }

    Method (_STA) { Return (0xf) }
  }
