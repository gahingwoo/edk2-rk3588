/** @file
 *
 *  Secondary System Description Table (SSDT), OEM table ID "RKCPPC": CPU
 *  frequency and voltage scaling for an ACPI OS through CPPC (_CPC), a
 *  WFI idle state (_LPI) for every core, the platform-wide _OSC that grants
 *  both, and passive cooling on the CPU thermal zones.
 *
 *  Installed by AcpiPlatformDxe, together with Pcct.aslc, only on a board
 *  that sets PcdAcpiCpuDvfsSupported, with "CPU Frequency Scaling" enabled
 *  in setup and BL31 answering RK_SIP_CPPC_ENABLE (RK3588Cppc.h).  Without
 *  it the CPUs run at the clocks the firmware set ("CPU Performance").
 *
 *  _CPC
 *  ----
 *  Three frequency domains, one per cluster: CPU0-3 (A55, vdd_cpu_lit_s0),
 *  CPU4-5 and CPU6-7 (A76, vdd_cpu_big0_s0 / vdd_cpu_big1_s0).  The CPUs of
 *  a domain share one register block in the PCC subspace and the domain is
 *  _PSD SW_ANY: the OS coordinates and writes one request per domain.
 *  Performance is in MHz, so Lowest/Nominal Frequency equal the levels:
 *
 *    A55  1008 .. 1800 MHz      A76  1200 .. 2400 MHz
 *
 *  which are mainline Linux's OPPs (rk3588-opp.dtsi).  BL31 picks the
 *  lowest OPP at or above the request and sets its voltage and clock
 *  (voltage first on the way up), so a request never gets more voltage
 *  than the firmware's own top setting: 0.950 V A55, 1.000 V A76.
 *
 *  Reference and Delivered Performance Counter are kept by BL31 from the
 *  system counter and the rate it set; their ratio is the delivered
 *  performance.  Performance Limited bit 0 is set when a request could not
 *  be applied (regulator error), and the domain then stays where it was.
 *
 *  _LPI
 *  ----
 *  The same WFI-only state as the RK3576 boards' CpuIdleWfi.asl.  Windows
 *  needs an idle state to keep idle time out of its busy accounting
 *  (without one every core looks 100 % busy), and a CPPC OS that thinks
 *  every core is busy asks for the highest performance all the time.
 *  Nothing is powered down and no timer stops.
 *
 *  Thermal
 *  -------
 *  _PSV 85.0 C on the big-core and little-core zones (Thermal.asl TZ01,
 *  TZ02, TZ03; mainline's alert trip points), with the cores of each zone
 *  in _PSL: above it the OS lowers their performance.  _CRT (105 C) and
 *  the TSADC's hardware shutdown (110 C) are unchanged.  A zone that
 *  cannot read the TSADC reports 100.0 C and so throttles: the safe side.
 *
 *  The domains' register blocks are in RK3588Cppc.h; BL31 serves them
 *  (rk3588_cppc.c).
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("Cppc.aml", "SSDT", 2, "RKCP  ", "RKCPPC  ", 1)
{
  External (\_SB.PKG0, DeviceObj)
  External (\_SB.PKG0.CLU0.CPU0, DeviceObj)
  External (\_SB.PKG0.CLU0.CPU1, DeviceObj)
  External (\_SB.PKG0.CLU0.CPU2, DeviceObj)
  External (\_SB.PKG0.CLU0.CPU3, DeviceObj)
  External (\_SB.PKG0.CLU1.CPU4, DeviceObj)
  External (\_SB.PKG0.CLU1.CPU5, DeviceObj)
  External (\_SB.PKG0.CLU2.CPU6, DeviceObj)
  External (\_SB.PKG0.CLU2.CPU7, DeviceObj)
  External (\_SB.TZ01, ThermalZoneObj)
  External (\_SB.TZ02, ThermalZoneObj)
  External (\_SB.TZ03, ThermalZoneObj)

  Scope (\_SB)
  {
    //
    // Platform-wide _OSC (ACPI 6.5, 6.2.11.2).  Arg3 is the capabilities
    // buffer: DWORD 0 status, DWORD 1 the OS's support bits.  Grant bit 5
    // (_CPC), bit 6 (CPPC revision 2 and later) and bit 7 (_LPI, platform
    // coordinated) and clear the rest.
    //
    Method (_OSC, 4, NotSerialized)
    {
      CreateDWordField (Arg3, 0x00, STS0)
      If (Arg0 == ToUUID ("0811b06e-4a27-44f9-8d60-3cbbc22e7b48"))
      {
        If (Arg1 != One)
        {
          STS0 |= 0x0A          // unrecognized revision
          Return (Arg3)
        }

        If (SizeOf (Arg3) < 8)
        {
          STS0 |= 0x02          // _OSC failure
          Return (Arg3)
        }

        CreateDWordField (Arg3, 0x04, CAP0)
        If ((CAP0 & ~0xE0) != Zero)
        {
          STS0 |= 0x10          // capabilities masked
        }

        CAP0 &= 0xE0
        Return (Arg3)
      }

      STS0 |= 0x06              // unrecognized UUID
      Return (Arg3)
    }

    Scope (PKG0)
    {
      Name (PLPI, Package () {
        0,                      // Version
        0,                      // Level Index
        1,                      // Count
        Package () {            // State 0: WFI
          1,                    // Min Residency (us)
          1,                    // Worst Case Wakeup Latency (us)
          1,                    // Flags: enabled
          0,                    // Arch Context Lost Flags: none
          0,                    // Residency Counter Frequency
          0,                    // Enabled Parent State: none
          ResourceTemplate () { // Entry Method: FFH, WFI
            Register (FFixedHW, 0x20, 0x00, 0xFFFFFFFF, 0x03)
          },
          ResourceTemplate () { // Residency Counter: none
            Register (SystemMemory, 0, 0, 0, 0)
          },
          ResourceTemplate () { // Usage Counter: none
            Register (SystemMemory, 0, 0, 0, 0)
          },
          "WFI"
        }
      })
    }
  }

  Scope (\_SB.PKG0.CLU0.CPU0)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      1800,                                                           // Highest Performance
      1800,                                                           // Nominal Performance
      1008,                                                           // Lowest Nonlinear Performance
      1008,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x00, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x08, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x10, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x04, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      1800,                                                           // Reference Performance
      1008,                                                           // Lowest Frequency (MHz)
      1800                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 0, 0xFD, 4 }   // domain 0, SW_ANY, 4 CPUs
    })
  }

  Scope (\_SB.PKG0.CLU0.CPU1)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      1800,                                                           // Highest Performance
      1800,                                                           // Nominal Performance
      1008,                                                           // Lowest Nonlinear Performance
      1008,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x00, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x08, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x10, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x04, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      1800,                                                           // Reference Performance
      1008,                                                           // Lowest Frequency (MHz)
      1800                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 0, 0xFD, 4 }   // domain 0, SW_ANY, 4 CPUs
    })
  }

  Scope (\_SB.PKG0.CLU0.CPU2)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      1800,                                                           // Highest Performance
      1800,                                                           // Nominal Performance
      1008,                                                           // Lowest Nonlinear Performance
      1008,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x00, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x08, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x10, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x04, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      1800,                                                           // Reference Performance
      1008,                                                           // Lowest Frequency (MHz)
      1800                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 0, 0xFD, 4 }   // domain 0, SW_ANY, 4 CPUs
    })
  }

  Scope (\_SB.PKG0.CLU0.CPU3)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      1800,                                                           // Highest Performance
      1800,                                                           // Nominal Performance
      1008,                                                           // Lowest Nonlinear Performance
      1008,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x00, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x08, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x10, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x04, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      1800,                                                           // Reference Performance
      1008,                                                           // Lowest Frequency (MHz)
      1800                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 0, 0xFD, 4 }   // domain 0, SW_ANY, 4 CPUs
    })
  }

  Scope (\_SB.PKG0.CLU1.CPU4)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      2400,                                                           // Highest Performance
      2400,                                                           // Nominal Performance
      1200,                                                           // Lowest Nonlinear Performance
      1200,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x20, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x28, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x30, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x24, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      2400,                                                           // Reference Performance
      1200,                                                           // Lowest Frequency (MHz)
      2400                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 1, 0xFD, 2 }   // domain 1, SW_ANY, 2 CPUs
    })
  }

  Scope (\_SB.PKG0.CLU1.CPU5)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      2400,                                                           // Highest Performance
      2400,                                                           // Nominal Performance
      1200,                                                           // Lowest Nonlinear Performance
      1200,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x20, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x28, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x30, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x24, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      2400,                                                           // Reference Performance
      1200,                                                           // Lowest Frequency (MHz)
      2400                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 1, 0xFD, 2 }   // domain 1, SW_ANY, 2 CPUs
    })
  }

  Scope (\_SB.PKG0.CLU2.CPU6)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      2400,                                                           // Highest Performance
      2400,                                                           // Nominal Performance
      1200,                                                           // Lowest Nonlinear Performance
      1200,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x40, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x48, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x50, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x44, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      2400,                                                           // Reference Performance
      1200,                                                           // Lowest Frequency (MHz)
      2400                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 2, 0xFD, 2 }   // domain 2, SW_ANY, 2 CPUs
    })
  }

  Scope (\_SB.PKG0.CLU2.CPU7)
  {
    Method (_LPI, 0, NotSerialized) { Return (\_SB.PKG0.PLPI) }
    Name (_CPC, Package () {
      23,                                                             // NumEntries
      3,                                                              // Revision
      2400,                                                           // Highest Performance
      2400,                                                           // Nominal Performance
      1200,                                                           // Lowest Nonlinear Performance
      1200,                                                           // Lowest Performance
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Guaranteed Performance Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x40, 0) },         // Desired Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Minimum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Maximum Performance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Performance Reduction Tolerance Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Time Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Counter Wraparound Time
      ResourceTemplate () { Register (PCC, 64, 0, 0x48, 0) },         // Reference Performance Counter Register
      ResourceTemplate () { Register (PCC, 64, 0, 0x50, 0) },         // Delivered Performance Counter Register
      ResourceTemplate () { Register (PCC, 32, 0, 0x44, 0) },         // Performance Limited Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // CPPC Enable Register
      0,                                                              // Autonomous Selection Enable
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Autonomous Activity Window Register
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },    // Energy Performance Preference Register
      2400,                                                           // Reference Performance
      1200,                                                           // Lowest Frequency (MHz)
      2400                                                            // Nominal Frequency (MHz)
    })
    Name (_PSD, Package () {
      Package () { 5, 0, 2, 0xFD, 2 }   // domain 2, SW_ANY, 2 CPUs
    })
  }

#if FixedPcdGetBool (PcdAcpiCpuDvfsDiag)
  //
  // Diagnostics (PcdAcpiCpuDvfsDiag): BL31's CPPC counters (rk3588_cppc.c, its page at
  // 0x10D000) as two thermal zones without trip points, so that Windows
  // shows them where no serial console is: MSAcpi_ThermalZoneTemperature
  // (root\wmi) CurrentTemperature - 2732 is the count, modulo 10000.
  //   TZCD  doorbell interrupts BL31 took
  //   TZCE  PCC commands it completed (Read + Write)
  //
  Scope (\_SB)
  {
    OperationRegion (CPDG, SystemMemory, 0x0010D000, 0x20)
    Field (CPDG, DWordAcc, NoLock, Preserve) {
      DMAG, 32,     // "CPDG" once BL31 has set the page up
      DVER, 32,
      DENA, 32,     // RK_SIP_CPPC_ENABLE calls
      DIRQ, 32,     // doorbell interrupts
      DRDS, 32,     // Read commands
      DWRS, 32,     // Write commands
      DOTH, 32,     // other commands
      DLCM, 32,     // last command
    }

    ThermalZone (TZCD) {
      Name (_STR, Unicode ("CPPC diagnostic: doorbell interrupts"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        If (DMAG != 0x47445043) { Return (2732) }
        Return (2732 + (DIRQ % 10000))
      }
    }

    //
    // MAILBOX0 itself (B2A side): TZCF shows B2A_INTEN * 16 + B2A_STATUS
    // (channel bits), TZCG the last value written to channel 1's B2A_DAT,
    // so a doorbell that set the status without reaching BL31 shows here.
    //
    OperationRegion (MBX0, SystemMemory, 0xFEC60028, 0x18)
    Field (MBX0, DWordAcc, NoLock, Preserve) {
      MIEN, 32,     // 0x28 B2A_INTEN
      MSTA, 32,     // 0x2C B2A_STATUS
          , 64,     // 0x30/0x34 channel 0
      MCM1, 32,     // 0x38 B2A_CMD_1
      MDA1, 32,     // 0x3C B2A_DAT_1
    }

    ThermalZone (TZCF) {
      Name (_STR, Unicode ("CPPC diagnostic: mailbox INTEN*16+STATUS"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        Return (2732 + ((MIEN & 0xF) * 16) + (MSTA & 0xF))
      }
    }

    ThermalZone (TZCG) {
      Name (_STR, Unicode ("CPPC diagnostic: mailbox channel 1 DAT"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        Return (2732 + (MDA1 % 10000))
      }
    }

    //
    // TZCH: BL31's poll timer ticks (diagnostics page 0x54), modulo 10000;
    // TZCI: commands the poll found (0x58).
    //
    OperationRegion (CPD2, SystemMemory, 0x0010D054, 0x08)
    Field (CPD2, DWordAcc, NoLock, Preserve) {
      DTCK, 32,
      DPOL, 32,
    }

    ThermalZone (TZCH) {
      Name (_STR, Unicode ("CPPC diagnostic: poll timer ticks"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        If (DMAG != 0x47445043) { Return (2732) }
        Return (2732 + (DTCK % 10000))
      }
    }

    ThermalZone (TZCI) {
      Name (_STR, Unicode ("CPPC diagnostic: commands found by the poll"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        If (DMAG != 0x47445043) { Return (2732) }
        Return (2732 + (DPOL % 10000))
      }
    }

    ThermalZone (TZCE) {
      Name (_STR, Unicode ("CPPC diagnostic: PCC commands completed"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        If (DMAG != 0x47445043) { Return (2732) }
        Return (2732 + ((DRDS + DWRS) % 10000))
      }
    }
    //
    // TZCJ / TZCK: the clock BL31 set for the big cores 0-1 and the little
    // cluster, in MHz (diagnostics page 0x30 / 0x2C).
    //
    OperationRegion (CPD3, SystemMemory, 0x0010D02C, 0x08)
    Field (CPD3, DWordAcc, NoLock, Preserve) {
      DML0, 32,
      DMB0, 32,
    }

    ThermalZone (TZCJ) {
      Name (_STR, Unicode ("CPPC diagnostic: A76 cores 0-1 MHz"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        If (DMAG != 0x47445043) { Return (2732) }
        Return (2732 + DMB0)
      }
    }

    ThermalZone (TZCK) {
      Name (_STR, Unicode ("CPPC diagnostic: A55 cluster MHz"))
      Name (_TZP, 50)
      Method (_TMP, 0, Serialized) {
        If (DMAG != 0x47445043) { Return (2732) }
        Return (2732 + DML0)
      }
    }
  }
#endif

  // Passive cooling of CPU4, CPU5
  Scope (\_SB.TZ01)
  {
    Method (_PSV, 0, NotSerialized) { Return (3582) }   // 85.0 C
    Name (_PSL, Package () { \_SB.PKG0.CLU1.CPU4, \_SB.PKG0.CLU1.CPU5 })
    Name (_TC1, 2)
    Name (_TC2, 3)
    Name (_TSP, 10)                                     // 1.0 s
  }

  // Passive cooling of CPU6, CPU7
  Scope (\_SB.TZ02)
  {
    Method (_PSV, 0, NotSerialized) { Return (3582) }   // 85.0 C
    Name (_PSL, Package () { \_SB.PKG0.CLU2.CPU6, \_SB.PKG0.CLU2.CPU7 })
    Name (_TC1, 2)
    Name (_TC2, 3)
    Name (_TSP, 10)                                     // 1.0 s
  }

  // Passive cooling of CPU0-3
  Scope (\_SB.TZ03)
  {
    Method (_PSV, 0, NotSerialized) { Return (3582) }   // 85.0 C
    Name (_PSL, Package () { \_SB.PKG0.CLU0.CPU0, \_SB.PKG0.CLU0.CPU1, \_SB.PKG0.CLU0.CPU2, \_SB.PKG0.CLU0.CPU3 })
    Name (_TC1, 2)
    Name (_TC2, 3)
    Name (_TSP, 10)                                     // 1.0 s
  }
}
