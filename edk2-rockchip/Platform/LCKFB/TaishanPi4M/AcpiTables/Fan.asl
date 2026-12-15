/** @file
 *
 *  Secondary System Description Table (SSDT): the TaishanPi 4M fan as ACPI
 *  cooling devices, with active trip points on the package thermal zone.
 *
 *  Installed only when "Fan Mode" in setup (PcdAcpiFanControl) is
 *  Performance, Balanced or Quiet: with "Always on" (the default) or "Off"
 *  AcpiPlatformDxe skips any SSDT with OEM table ID "RKFAN", the DSDT's
 *  zones then only report the temperature and the fan stays at the speed
 *  the firmware set (100%, or 0% for Off).
 *
 *  Model: ACPI 1.0 fans
 *  --------------------
 *
 *  Windows controls a fan with its inbox ACPI driver only as an ACPI 1.0,
 *  D-state fan: a PNP0C0B device that a thermal zone's _ALx lists, put in D0
 *  (on) or D3 (off) when the zone's temperature crosses _ACx.  The ACPI 4.0
 *  fan objects _FIF, _FPS and _FSL are not supported; only _FST is, and only
 *  for reporting.  ("Thermal management in Windows", section "Fan control by
 *  ACPI thermal zone".)  More than one speed means several "fans" for one
 *  physical fan, more of them on meaning faster.
 *
 *  So there are three PNP0C0B devices, FAN0..FAN2, each powered by its own
 *  power resource FPR0..FPR2.  The power resources only set a bit in FNST;
 *  the fan speed is the one for the highest bit that is set.
 *
 *  Zone: TZ00, TSADC channel 0, the package sensor.  The board's Linux
 *  device tree drives its fan from the same zone (package-thermal, active
 *  trips at 55 and 65 C).
 *
 *  Trip points follow the fan mode's on-point T, \_SB.FTON, which
 *  AcpiPlatformDxe patches before installing the table: Performance 50 C,
 *  Balanced 60 C, Quiet 70 C.
 *
 *          on at   off below   fan    duty
 *    _AC2  T       T - 10 C    FAN0   100%
 *    _AC1  T + 10  T + 5 C     FAN1   100%
 *    _AC0  T + 20  T + 15 C    FAN2   100%
 *    below all      -           -       0%
 *
 *  Every level is 100%, as on the RK3576 boards, whose fans do not run
 *  usefully at partial duty.  This fan's behaviour at partial duty is not
 *  measured (the Linux device tree's cooling levels are marked "verify on
 *  board"); a fan that takes partial duty only needs FDL0/FDL1 changed.
 *
 *  No _CRT or _HOT here: the zones' _CRT is in Thermal.asl, in the DSDT,
 *  whether or not this table is installed; above it the firmware armed the
 *  hardware TSHUT.  The highest trip (Quiet, 90 C) stays below both and
 *  below TBAD (100.0 C), so an untrusted reading runs the fan at full speed.
 *
 *  Hysteresis: each _ACx returns its level's on-point while that level's
 *  power resource is off and its off-point while it is on.  OSPM re-reads
 *  the trip points only on Notify 0x81, so FNSE sends one to TZ00 whenever a
 *  power resource really changed, after releasing FNMX.  The levels stay in
 *  descending order whatever their state.
 *
 *  FNST starts at 7, all three on, because the firmware leaves the fan at
 *  100%: the power resources' _STA tell the OS the truth, and the OS turns
 *  off what the temperature does not need.  If it never does, the fan stays
 *  at full speed, which is the safe way to fail.
 *
 *  PWM writes
 *  ----------
 *
 *  The fan is PWM11: controller 2 (0xFEBE0000) channel 3, registers at
 *  0xFEBE0030 (PwmFanIoSetup in this board's RockchipPlatformLib.c, pin
 *  GPIO3_D5 function 0xB).  This is the RK3588 PWM v1 layout, the
 *  "rockchip,rk3328-pwm" one of Linux's pwm-rockchip: PERIOD_HPR +0x4,
 *  DUTY_LPR +0x8, CTRL +0xC with PWM_EN [0], mode [2:1] (1 continuous) and
 *  LOCK [6].  A speed change sets LOCK, writes DUTY as a fraction of the
 *  PERIOD the firmware programmed, then clears LOCK, which commits the new
 *  duty at the end of the current period (rockchip_pwm_config in Linux,
 *  RkPwmSetConfig here).  Nothing is written unless CTRL reads back enabled
 *  in continuous mode and PERIOD is not 0, i.e. unless the channel is still
 *  running as the firmware left it.  Polarity is the firmware's: duty
 *  positive, so DUTY = PERIOD is the pin held high, full speed.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("Fan.aml", "SSDT", 2, "RKCP  ", "RKFAN   ", 1)
{
  External (\_SB.TZ00, ThermalZoneObj)

  Scope (\_SB) {
    OperationRegion (FPWM, SystemMemory, 0xFEBE0030, 0x10)
    Field (FPWM, DWordAcc, NoLock, Preserve) {
      Offset (0x04),
      FPER, 32,     // PERIOD_HPR, in PWM clock cycles
      FDTY, 32,     // DUTY_LPR, in PWM clock cycles
      FCTL, 32,     // CTRL: [6] LOCK, [2:1] mode, [0] PWM_EN
    }

    Mutex (FNMX, 0)
    Name (FNST, 7)  // bit n: FPRn on

    // Fan mode on-point, tenths of a kelvin: 3232 Performance (50.0 C),
    // 3332 Balanced (60.0 C), 3432 Quiet (70.0 C).  Patched by
    // AcpiPlatformDxe; every value keeps the WordConst encoding.
    Name (FTON, 3332)

    // Duty in percent for each level, FAN0..FAN2, and with all off
    Name (FDL0, 100)
    Name (FDL1, 100)
    Name (FDL2, 100)
    Name (FDLO, 0)

    // Called with FNMX held
    Method (FNUP, 0, Serialized) {
      Local2 = FCTL
      If ((Local2 & 7) != 3) {
        Return ()
      }

      Local1 = FPER
      If (Local1 == 0) {
        Return ()
      }

      If (FNST & 4) {
        Local0 = FDL2
      } ElseIf (FNST & 2) {
        Local0 = FDL1
      } ElseIf (FNST & 1) {
        Local0 = FDL0
      } Else {
        Local0 = FDLO
      }

      FCTL = Local2 | 0x40
      FDTY = (Local1 * Local0) / 100
      FCTL = Local2 & 0xFFFFFFBF
    }

    Method (FNSE, 2, Serialized) {
      // Arg0: bit, Arg1: 1 on / 0 off
      Acquire (FNMX, 0xFFFF)
      Local0 = FNST
      If (Arg1) {
        FNST |= Arg0
      } Else {
        FNST &= (0x7 ^ Arg0)
      }
      Local1 = (FNST != Local0)
      FNUP ()
      Release (FNMX)

      // The level's trip point moved (hysteresis): have OSPM re-read them
      If (Local1) {
        Notify (\_SB.TZ00, 0x81)
      }
    }

    // Arg0: level bit, Arg1: on-point, Arg2: off-point
    Method (FTRP, 3, NotSerialized) {
      If (FNST & Arg0) {
        Return (Arg2)
      }
      Return (Arg1)
    }

    PowerResource (FPR0, 0, 0) {
      Method (_STA) { Return ((FNST >> 0) & 1) }
      Method (_ON)  { FNSE (1, 1) }
      Method (_OFF) { FNSE (1, 0) }
    }

    PowerResource (FPR1, 0, 0) {
      Method (_STA) { Return ((FNST >> 1) & 1) }
      Method (_ON)  { FNSE (2, 1) }
      Method (_OFF) { FNSE (2, 0) }
    }

    PowerResource (FPR2, 0, 0) {
      Method (_STA) { Return ((FNST >> 2) & 1) }
      Method (_ON)  { FNSE (4, 1) }
      Method (_OFF) { FNSE (4, 0) }
    }

    Device (FAN0) {
      Name (_HID, EISAID ("PNP0C0B"))
      Name (_UID, 0)
      Name (_PR0, Package () { FPR0 })
    }

    Device (FAN1) {
      Name (_HID, EISAID ("PNP0C0B"))
      Name (_UID, 1)
      Name (_PR0, Package () { FPR1 })
    }

    Device (FAN2) {
      Name (_HID, EISAID ("PNP0C0B"))
      Name (_UID, 2)
      Name (_PR0, Package () { FPR2 })
    }
  }

  // Active trip points, tenths of a kelvin (2732 = 0.0 C), greatest first.
  Scope (\_SB.TZ00) {
    Method (_AC0, 0, NotSerialized) {
      Return (\_SB.FTRP (4, \_SB.FTON + 200, \_SB.FTON + 150))
    }
    Name (_AL0, Package () { \_SB.FAN2 })
    Method (_AC1, 0, NotSerialized) {
      Return (\_SB.FTRP (2, \_SB.FTON + 100, \_SB.FTON + 50))
    }
    Name (_AL1, Package () { \_SB.FAN1 })
    Method (_AC2, 0, NotSerialized) {
      Return (\_SB.FTRP (1, \_SB.FTON, \_SB.FTON - 100))
    }
    Name (_AL2, Package () { \_SB.FAN0 })
  }
}
