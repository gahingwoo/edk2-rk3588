/** @file
 *
 *  RK3588 TSADC thermal zones: temperature read-out and a critical trip.
 *
 *  Included inside Scope (\_SB).  One zone per TSADC channel, in the order
 *  of rk3588_tsadc_data and the rk3588-base.dtsi thermal-zones:
 *
 *    TZ00  channel 0, top of the die (package-thermal)
 *    TZ01  channel 1, big cores 0-1 (bigcore0-thermal)
 *    TZ02  channel 2, big cores 2-3 (bigcore2-thermal)
 *    TZ03  channel 3, little cores (littlecore-thermal)
 *    TZ04  channel 4, centre (center-thermal)
 *    TZ05  channel 5, GPU (gpu-thermal)
 *    TZ06  channel 6, NPU (npu-thermal)
 *
 *  Trip points
 *  -----------
 *
 *    110 C  TSHUT: the TSADC itself resets the chip through the CRU, armed
 *           by RK3588Dxe (Tsadc.c) at boot from PcdTsadcTshutTemp.  It needs
 *           no OS and no driver.
 *    105 C  _CRT, here, in every zone: the OS shuts down in an orderly way
 *           before the hardware resets it.  RK3588AcpiPlatformDxe sets TCRT
 *           to 5 C below PcdTsadcTshutTemp when that is not 0.
 *
 *  No _HOT: Windows answers _HOT with a hibernate, and this platform has no
 *  S4.  No _PSV, _TC1, _TC2 or _TSP either: passive cooling needs something
 *  that can slow down, so those come in SSDTs of their own, with the setup
 *  option that gives the OS that something.  Cppc.asl has them for the CPU
 *  zones TZ01 to TZ03, GpuCool.asl for the GPU zone TZ05.
 *
 *  The firmware leaves the TSADC sampling in auto mode with no interrupt.
 *  Nothing notifies these zones, so _TZP asks the OS to poll.  The zones only
 *  read the data registers; they never write the TSADC or the CRU.
 *
 *  Conversion
 *  ----------
 *
 *  Mainline's rk3588_code_table (drivers/thermal/rockchip_thermal.c),
 *  linear between rows, with the same integer division as
 *  rk_tsadcv2_code_to_temp ():
 *
 *    code 215..285   -40 C .. 25 C
 *    code 285..350    25 C .. 85 C
 *    code 350..395    85 C .. 125 C
 *    code 395..511   125 C
 *
 *  AML integers are unsigned, so the table is evaluated as millidegrees
 *  above -40 C and 233150 (-40 C in millikelvin) is added.  No trim: RK3588
 *  has none in mainline.
 *
 *  A data word below code 215 (including 0, before the first sample) or with
 *  bits above the 9-bit data mask set is not a temperature and returns TBAD,
 *  3732 (100.0 C).  So does every read while TSEN is 0.  An untrusted
 *  reading has to look hot, not cool, but stays below _CRT so that it never
 *  shuts the machine down.  100.0 C exactly in a tool that shows the zones
 *  means this.  A data word above the table (396-511) is a real reading of
 *  125 C or more, as in mainline, and is above _CRT.
 *
 *  Temperature sensor devices
 *  --------------------------
 *
 *  TSN0..TSN6, _HID RKCP0E50, one per channel, for woa-rockchip's rktsadc
 *  driver.  Hidden, and the zones as above, while TSDV is 0.  With "Thermal
 *  Sensor Driver" enabled in setup (PcdAcpiThermalSensor) AcpiPlatformDxe
 *  sets TSDV to 1 when Windows boots, and each zone then names its sensor
 *  with _DSM function 2 and _DEP (Microsoft Learn, PC thermal management
 *  design guide, "Temperature sensor", implementation 1; "Device-Specific
 *  Method for Microsoft Thermal Extensions").  The driver reads the
 *  temperature through RTMP, so the conversion and TBAD stay here.
 *
 *  A zone whose _DEP names a device without a driver does not start, and
 *  then its _CRT does nothing.  So TSDV may only be 1 with rktsadc
 *  installed; the hardware TSHUT works either way.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

// 1 once RK3588AcpiPlatformDxe has seen the TSADC out of reset, clocked and
// sampling.  While 0 the zones never touch the TSADC.
Name (TSEN, 0)
Name (TBAD, 3732)   // what _TMP returns for a reading it cannot trust: 100.0 C
Name (TCRT, 3782)   // _CRT of every zone: 105.0 C (tenths of a kelvin, 2732 = 0 C)

// TSADC_DATA0..6 (rockchip_thermal.c TSADCV3_DATA)
OperationRegion (TSAD, SystemMemory, 0xFEC0002C, 0x1C)
Field (TSAD, DWordAcc, NoLock, Preserve) {
  TSD0, 32,
  TSD1, 32,
  TSD2, 32,
  TSD3, 32,
  TSD4, 32,
  TSD5, 32,
  TSD6, 32,
}

// Arg0: raw data word.  Returns tenths of a kelvin.
Method (TSCV, 1, Serialized) {
  Local0 = Arg0
  If ((Local0 > 0x1FF) || (Local0 < 215)) {
    Return (TBAD)
  }

  If (Local0 <= 285) {
    Local1 = (65000 * (Local0 - 215)) / 70
  } ElseIf (Local0 <= 350) {
    Local1 = 65000 + ((60000 * (Local0 - 285)) / 65)
  } ElseIf (Local0 <= 395) {
    Local1 = 125000 + ((40000 * (Local0 - 350)) / 45)
  } Else {
    Local1 = 165000
  }

  // millidegrees above -40 C + 233150 = millikelvin; round to 0.1 K
  Return ((Local1 + 233150 + 50) / 100)
}

// Arg0: channel.  The data register, or TBAD while the TSADC is not running.
Method (TSRD, 1, Serialized) {
  If (TSEN == 0) {
    Return (TBAD)
  }

  Switch (ToInteger (Arg0)) {
    Case (0) { Local0 = TSD0 }
    Case (1) { Local0 = TSD1 }
    Case (2) { Local0 = TSD2 }
    Case (3) { Local0 = TSD3 }
    Case (4) { Local0 = TSD4 }
    Case (5) { Local0 = TSD5 }
    Default  { Local0 = TSD6 }
  }

  Return (TSCV (Local0))
}

// 1: the zones take their temperature from the rktsadc devices below; 0:
// from _TMP.  Patched by AcpiPlatformDxe, which takes the first match: keep
// it a plain Name, before every use, since a short "If (TSDV)" can encode as
// the same bytes.
Name (TSDV, 0)

Device (TSN0) {
  Name (_HID, "RKCP0E50")
  Name (_UID, 0)
  Method (_STA, 0, NotSerialized) {
    If (TSDV) { Return (0xF) }
    Return (0)
  }
  Method (RTMP, 0, NotSerialized) { Return (TSRD (0)) }
}

Device (TSN1) {
  Name (_HID, "RKCP0E50")
  Name (_UID, 1)
  Method (_STA, 0, NotSerialized) {
    If (TSDV) { Return (0xF) }
    Return (0)
  }
  Method (RTMP, 0, NotSerialized) { Return (TSRD (1)) }
}

Device (TSN2) {
  Name (_HID, "RKCP0E50")
  Name (_UID, 2)
  Method (_STA, 0, NotSerialized) {
    If (TSDV) { Return (0xF) }
    Return (0)
  }
  Method (RTMP, 0, NotSerialized) { Return (TSRD (2)) }
}

Device (TSN3) {
  Name (_HID, "RKCP0E50")
  Name (_UID, 3)
  Method (_STA, 0, NotSerialized) {
    If (TSDV) { Return (0xF) }
    Return (0)
  }
  Method (RTMP, 0, NotSerialized) { Return (TSRD (3)) }
}

Device (TSN4) {
  Name (_HID, "RKCP0E50")
  Name (_UID, 4)
  Method (_STA, 0, NotSerialized) {
    If (TSDV) { Return (0xF) }
    Return (0)
  }
  Method (RTMP, 0, NotSerialized) { Return (TSRD (4)) }
}

Device (TSN5) {
  Name (_HID, "RKCP0E50")
  Name (_UID, 5)
  Method (_STA, 0, NotSerialized) {
    If (TSDV) { Return (0xF) }
    Return (0)
  }
  Method (RTMP, 0, NotSerialized) { Return (TSRD (5)) }
}

Device (TSN6) {
  Name (_HID, "RKCP0E50")
  Name (_UID, 6)
  Method (_STA, 0, NotSerialized) {
    If (TSDV) { Return (0xF) }
    Return (0)
  }
  Method (RTMP, 0, NotSerialized) { Return (TSRD (6)) }
}

ThermalZone (TZ00) {
  Name (_STR, Unicode ("SoC top (TSADC 0)"))
  Name (_TZP, 50)     // poll every 5.0 s
  Method (_CRT, 0, NotSerialized) { Return (TCRT) }
  Method (_TMP, 0, NotSerialized) { Return (TSRD (0)) }
  Method (_DEP, 0, NotSerialized) {
    If (TSDV) { Return (Package () { \_SB.TSN0 }) }
    Return (Package () { })
  }
  Method (_DSM, 4, Serialized) {
    If (TSDV && (Arg0 == ToUUID ("14d399cd-7a27-4b18-8fb4-7cb7b9f4e500"))) {
      Switch (ToInteger (Arg2)) {
        Case (0) { Return (Buffer () { 0x05 }) }   // functions 0 and 2
        Case (2) { Return ("\\_SB.TSN0") }         // the zone's sensor
      }
    }
    Return (Buffer () { 0x00 })
  }
}

ThermalZone (TZ01) {
  Name (_STR, Unicode ("Big cores 0-1 (TSADC 1)"))
  Name (_TZP, 50)
  Method (_CRT, 0, NotSerialized) { Return (TCRT) }
  Method (_TMP, 0, NotSerialized) { Return (TSRD (1)) }
  Method (_DEP, 0, NotSerialized) {
    If (TSDV) { Return (Package () { \_SB.TSN1 }) }
    Return (Package () { })
  }
  Method (_DSM, 4, Serialized) {
    If (TSDV && (Arg0 == ToUUID ("14d399cd-7a27-4b18-8fb4-7cb7b9f4e500"))) {
      Switch (ToInteger (Arg2)) {
        Case (0) { Return (Buffer () { 0x05 }) }   // functions 0 and 2
        Case (2) { Return ("\\_SB.TSN1") }         // the zone's sensor
      }
    }
    Return (Buffer () { 0x00 })
  }
}

ThermalZone (TZ02) {
  Name (_STR, Unicode ("Big cores 2-3 (TSADC 2)"))
  Name (_TZP, 50)
  Method (_CRT, 0, NotSerialized) { Return (TCRT) }
  Method (_TMP, 0, NotSerialized) { Return (TSRD (2)) }
  Method (_DEP, 0, NotSerialized) {
    If (TSDV) { Return (Package () { \_SB.TSN2 }) }
    Return (Package () { })
  }
  Method (_DSM, 4, Serialized) {
    If (TSDV && (Arg0 == ToUUID ("14d399cd-7a27-4b18-8fb4-7cb7b9f4e500"))) {
      Switch (ToInteger (Arg2)) {
        Case (0) { Return (Buffer () { 0x05 }) }   // functions 0 and 2
        Case (2) { Return ("\\_SB.TSN2") }         // the zone's sensor
      }
    }
    Return (Buffer () { 0x00 })
  }
}

ThermalZone (TZ03) {
  Name (_STR, Unicode ("Little cores (TSADC 3)"))
  Name (_TZP, 50)
  Method (_CRT, 0, NotSerialized) { Return (TCRT) }
  Method (_TMP, 0, NotSerialized) { Return (TSRD (3)) }
  Method (_DEP, 0, NotSerialized) {
    If (TSDV) { Return (Package () { \_SB.TSN3 }) }
    Return (Package () { })
  }
  Method (_DSM, 4, Serialized) {
    If (TSDV && (Arg0 == ToUUID ("14d399cd-7a27-4b18-8fb4-7cb7b9f4e500"))) {
      Switch (ToInteger (Arg2)) {
        Case (0) { Return (Buffer () { 0x05 }) }   // functions 0 and 2
        Case (2) { Return ("\\_SB.TSN3") }         // the zone's sensor
      }
    }
    Return (Buffer () { 0x00 })
  }
}

ThermalZone (TZ04) {
  Name (_STR, Unicode ("SoC centre (TSADC 4)"))
  Name (_TZP, 50)
  Method (_CRT, 0, NotSerialized) { Return (TCRT) }
  Method (_TMP, 0, NotSerialized) { Return (TSRD (4)) }
  Method (_DEP, 0, NotSerialized) {
    If (TSDV) { Return (Package () { \_SB.TSN4 }) }
    Return (Package () { })
  }
  Method (_DSM, 4, Serialized) {
    If (TSDV && (Arg0 == ToUUID ("14d399cd-7a27-4b18-8fb4-7cb7b9f4e500"))) {
      Switch (ToInteger (Arg2)) {
        Case (0) { Return (Buffer () { 0x05 }) }   // functions 0 and 2
        Case (2) { Return ("\\_SB.TSN4") }         // the zone's sensor
      }
    }
    Return (Buffer () { 0x00 })
  }
}

ThermalZone (TZ05) {
  Name (_STR, Unicode ("GPU (TSADC 5)"))
  Name (_TZP, 50)
  Method (_CRT, 0, NotSerialized) { Return (TCRT) }
  Method (_TMP, 0, NotSerialized) { Return (TSRD (5)) }
  Method (_DEP, 0, NotSerialized) {
    If (TSDV) { Return (Package () { \_SB.TSN5 }) }
    Return (Package () { })
  }
  Method (_DSM, 4, Serialized) {
    If (TSDV && (Arg0 == ToUUID ("14d399cd-7a27-4b18-8fb4-7cb7b9f4e500"))) {
      Switch (ToInteger (Arg2)) {
        Case (0) { Return (Buffer () { 0x05 }) }   // functions 0 and 2
        Case (2) { Return ("\\_SB.TSN5") }         // the zone's sensor
      }
    }
    Return (Buffer () { 0x00 })
  }
}

ThermalZone (TZ06) {
  Name (_STR, Unicode ("NPU (TSADC 6)"))
  Name (_TZP, 50)
  Method (_CRT, 0, NotSerialized) { Return (TCRT) }
  Method (_TMP, 0, NotSerialized) { Return (TSRD (6)) }
  Method (_DEP, 0, NotSerialized) {
    If (TSDV) { Return (Package () { \_SB.TSN6 }) }
    Return (Package () { })
  }
  Method (_DSM, 4, Serialized) {
    If (TSDV && (Arg0 == ToUUID ("14d399cd-7a27-4b18-8fb4-7cb7b9f4e500"))) {
      Switch (ToInteger (Arg2)) {
        Case (0) { Return (Buffer () { 0x05 }) }   // functions 0 and 2
        Case (2) { Return ("\\_SB.TSN6") }         // the zone's sensor
      }
    }
    Return (Buffer () { 0x00 })
  }
}
