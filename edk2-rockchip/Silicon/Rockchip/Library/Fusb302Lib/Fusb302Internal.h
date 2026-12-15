/** @file
 *
 *  What Fusb302Lib.c shares with Fusb302Pd.c: the polled I2C transfers to
 *  the chip at 0x22 and the bus set-up around them.  Not a library class;
 *  nothing outside this library includes it.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef FUSB302_INTERNAL_H_
#define FUSB302_INTERNAL_H_

#include <Library/Fusb302Lib.h>

//
// SCL rates: the CC measurement at 100 kHz, the PD exchange faster (the
// FUSB302 takes 1 MHz, an RK8602 on the same bus 400 kHz).
//
#define FUSB302_I2C_HZ_PROBE  100000
#define FUSB302_I2C_HZ_PD     350000

typedef struct {
  UINT32    ClkSel;
  UINT32    ClkDiv;
} FUSB302_BUS_SAVED;

BOOLEAN
Fusb302RegWrite (
  IN UINTN  Base,
  IN UINT8  Reg,
  IN UINT8  Val
  );

BOOLEAN
Fusb302RegRead (
  IN  UINTN  Base,
  IN  UINT8  Reg,
  OUT UINT8  *Val
  );

BOOLEAN
Fusb302RegWriteBurst (
  IN UINTN        Base,
  IN UINT8        Reg,
  IN CONST UINT8  *Data,
  IN UINTN        Len
  );

BOOLEAN
Fusb302RegReadBurst (
  IN  UINTN  Base,
  IN  UINT8  Reg,
  OUT UINT8  *Data,
  IN  UINTN  Len
  );

/**
  Take the controller for a series of transfers at SclHz.

  @retval FALSE  It is in the middle of someone else's transfer; nothing
                 was changed.
**/
BOOLEAN
Fusb302BusOpen (
  IN  CONST FUSB302_BUS  *Bus,
  IN  UINT32             SclHz,
  OUT FUSB302_BUS_SAVED  *Saved
  );

VOID
Fusb302BusClose (
  IN CONST FUSB302_BUS        *Bus,
  IN CONST FUSB302_BUS_SAVED  *Saved
  );

#endif // FUSB302_INTERNAL_H_
