/** @file
 *
 *  Secondary System Description Table (SSDT), OEM table ID "RKGPUC": passive
 *  cooling of the GPU, on the GPU thermal zone (Thermal.asl TZ05, TSADC
 *  channel 5).
 *
 *  Installed by AcpiPlatformDxe only on a board that sets
 *  PcdAcpiGpuCoolingSupported, with "GPU Thermal Throttling" enabled in
 *  setup.  Without it TZ05 has no passive trip point at all.  That cannot be
 *  done with a flag in the DSDT: a _PSV that exists is a trip point.
 *
 *  Above _PSV Windows gives every device in the zone's _TZD a performance
 *  percentage, 100 (no limit) down to 0, through the device driver's
 *  GUID_THERMAL_COOLING_INTERFACE (Microsoft Learn, PC thermal management
 *  design guide, "Thermal throttling algorithm" and "Thermally managed
 *  devices", "Graphics").  wddm-mali has the interface with its setting
 *  GpuDvfs 1 or 2 and takes the percentage as a limit on the GPU clock, next
 *  to its own 85 C limit.  An older driver, or GpuDvfs 0, does not opt in:
 *  the percentage then goes nowhere, the GPU stays as hot as without this
 *  table, and _TMP and _CRT (105 C) are the same as before.
 *
 *  _TZD, not _PSL: _PSL lists processors only.
 *
 *  _PSV  85.0 C, mainline's gpu-alert trip point (rk3588-base.dtsi) and
 *        wddm-mali's own.
 *  _TC1, _TC2, _TSP:  every _TSP, with temperatures in tenths of a kelvin,
 *          change [%] = _TC1 * (T - Tprevious) + _TC2 * (T - _PSV)
 *        One TSADC code is 0.9 C here.  With 1 and 1, a GPU 1 C over the trip
 *        point and steady loses 10 % every 2 s.  Slower than the CPU zones
 *        (Cppc.asl, 2, 3 and 1 s), since the GPU driver takes a clock step
 *        off by itself each second.
 *
 *  A TSADC that does not sample makes _TMP 100.0 C (TBAD) and so throttles:
 *  the safe side.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("GpuCool.aml", "SSDT", 2, "RKCP  ", "RKGPUC  ", 1)
{
  External (\_SB.GPU0, DeviceObj)
  External (\_SB.TZ05, ThermalZoneObj)

  Scope (\_SB.TZ05)
  {
    Method (_PSV, 0, NotSerialized) { Return (3582) }   // 85.0 C
    Name (_TZD, Package () { \_SB.GPU0 })
    Name (_TC1, 1)
    Name (_TC2, 1)
    Name (_TSP, 20)                                     // 2.0 s
  }
}
