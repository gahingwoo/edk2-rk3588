/** @file
 *
 *  "GPU clock limit" (750 MHz / 1 GHz): the decisions only, no register and
 *  no PMIC access here, so that tests/gpu-rail-host builds it on a PC.
 *
 *  Facts (mainline Linux):
 *  - rk3588-opp.dtsi gpu_opp_table: 300 to 600 MHz at 675 mV, 700 at
 *    700 mV, 800 at 750 mV, 900 at 800 mV, 1000 at 850 mV; every point's
 *    maximum is 850 mV.  One table for all bins.
 *  - rk3588-lckfb-tspi-4m.dts: the GPU's mali-supply and pd_gpu's
 *    domain-supply are both vdd_gpu_s0, RK806 dcdc-reg1 (BUCK1, on SPI),
 *    550 to 950 mV, regulator-ramp-delay 12500 uV/us, enable ramp 400 us.
 *    The board has no separate GPU memory supply, so there is no order or
 *    distance between two rails to keep.
 *  - RK806 BUCK below 1.5 V: 500 mV + 6.25 mV * VSEL (SpiLib/RK806.c).
 *  - rk3588-base.dtsi gpu-thermal: passive at 85 C, critical at 115 C.
 *
 *  The firmware raises the rail once, before the OS, and tells the driver
 *  the maximum and the voltage; the OS never writes the PMIC.  Anything
 *  that does not hold together is refused and the rail goes back to
 *  750 mV.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/
#ifndef GPU_CLOCK_LIMIT_H_
#define GPU_CLOCK_LIMIT_H_

#define GPU_CLOCK_LIMIT_750MHZ   0
#define GPU_CLOCK_LIMIT_1000MHZ  1

/* vdd_gpu_s0 as every firmware so far leaves it (Rk806Configure). */
#define GPU_RAIL_DEFAULT_UV  750000U
/* gpu_opp_table opp-1000000000, also the maximum of every point. */
#define GPU_RAIL_1GHZ_UV     850000U
#define GPU_RAIL_OPP_MAX_UV  850000U
/* The device tree's range for dcdc-reg1. */
#define GPU_RAIL_DT_MIN_UV   550000U
#define GPU_RAIL_DT_MAX_UV   950000U
/* RK806 BUCK, the range below 1.5 V. */
#define GPU_RAIL_BASE_UV     500000U
#define GPU_RAIL_STEP_UV     6250U
#define GPU_RAIL_VSEL_MAX    0xA0U
/* 100 mV at 12.5 mV/us is 8 us; the wait before the read-back is generous. */
#define GPU_RAIL_SETTLE_US   1000U

#define GPU_CLOCK_DEFAULT_MHZ  750U
#define GPU_CLOCK_MAX_MHZ      1000U

/* The voltage a rate needs, 0 above 1 GHz (gpu_opp_table, the lowest point
 * at or above the rate). */
static inline unsigned int
GpuOppMicrovolts (
  unsigned int  Mhz
  )
{
  static const struct {
    unsigned int    Mhz, Uv;
  } Opp[] = {
    { 600, 675000 }, { 700, 700000 }, { 800, 750000 }, { 900, 800000 }, { 1000, 850000 },
  };
  unsigned int  Index;

  for (Index = 0; Index < sizeof (Opp) / sizeof (Opp[0]); Index++) {
    if (Mhz <= Opp[Index].Mhz) {
      return Opp[Index].Uv;
    }
  }

  return 0;
}

/* What the setup option asks of the rail, in microvolts.  Anything but the
 * 1 GHz value asks nothing (0): the rail is not written at all. */
static inline unsigned int
GpuRailTargetUv (
  unsigned int  Option
  )
{
  return Option == GPU_CLOCK_LIMIT_1000MHZ ? GPU_RAIL_1GHZ_UV : 0;
}

/* May this voltage be written to BUCK1?  Only a whole VSEL step, inside the
 * device tree's range and not above the OPP table's maximum. */
static inline int
GpuRailWritable (
  unsigned int  Uv
  )
{
  if ((Uv < GPU_RAIL_DT_MIN_UV) || (Uv > GPU_RAIL_DT_MAX_UV) || (Uv > GPU_RAIL_OPP_MAX_UV)) {
    return 0;
  }

  if ((Uv < GPU_RAIL_BASE_UV) || (((Uv - GPU_RAIL_BASE_UV) % GPU_RAIL_STEP_UV) != 0)) {
    return 0;
  }

  return (Uv - GPU_RAIL_BASE_UV) / GPU_RAIL_STEP_UV <= GPU_RAIL_VSEL_MAX;
}

static inline unsigned int
GpuRailVsel (
  unsigned int  Uv
  )
{
  return (Uv - GPU_RAIL_BASE_UV) / GPU_RAIL_STEP_UV;
}

/* What the OS is told (GPU0 _DSD), from the option and the VSEL read back
 * after the write.  ReadOk is 0 when the PMIC could not be read.  Returns 1
 * when 1 GHz is granted; otherwise the 750 MHz and 750 mV of the option
 * off, and *Restore says the rail must be written back to 750 mV. */
static inline int
GpuClockLimitGrant (
  unsigned int  Option,
  int           ReadOk,
  unsigned int  ReadVsel,
  unsigned int  *MaxMhz,
  unsigned int  *RailUv,
  int           *Restore
  )
{
  unsigned int  Target = GpuRailTargetUv (Option);

  *MaxMhz  = GPU_CLOCK_DEFAULT_MHZ;
  *RailUv  = GPU_RAIL_DEFAULT_UV;
  *Restore = 0;
  if (Target == 0) {
    return 0;
  }

  if (!GpuRailWritable (Target) || !ReadOk || (ReadVsel != GpuRailVsel (Target)) ||
      (GpuOppMicrovolts (GPU_CLOCK_MAX_MHZ) != Target))
  {
    *Restore = 1;
    return 0;
  }

  *MaxMhz = GPU_CLOCK_MAX_MHZ;
  *RailUv = Target;
  return 1;
}

#endif
