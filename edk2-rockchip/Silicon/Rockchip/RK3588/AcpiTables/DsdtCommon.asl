/** @file
 *
 *  Copyright (c) 2024, Mario Bălănică <mariobalanica02@gmail.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include "AcpiTables.h"

Scope (\_SB_) {
  Include ("Scmi.asl")

#ifndef BOARD_THERMAL_ZONES
  //
  // The temperatures of the SoC and an orderly shutdown at 105 C, below the
  // TSADC's hardware reset at 110 C. Windows does both itself, without a
  // driver. A board that includes Thermal.asl in its own Dsdt.asl defines
  // BOARD_THERMAL_ZONES there.
  //
  include ("Thermal.asl")
#endif
}
