/** @file
 *
 *  Plug orientation and partner kind of a USB-C port from an FCS FUSB302,
 *  and the cheap checks for an attach or a detach while the firmware runs.
 *
 *  Moved here from the RK3576 tree's Rk3576Fusb302Lib.c (CM5-IO, TaishanPi
 *  3M) so RK3588 boards can use it; the I2C clock is now either a CRU mux
 *  to xin24m (RK3576) or a known functional clock (RK3588, clk_i2cN from
 *  the 200 MHz GPLL divider, PcdI2cClockFrequency).
 *
 *  The probe, in order:
 *
 *   1. DEVICE_ID is read.  No ACK: nothing else is written.
 *   2. Software reset (all registers to their power-on values: Rd on both CC
 *      lines, MDAC and comparator off), then the internal blocks are powered
 *      so the comparator and BC_LVL work.
 *   3. Passive check, Rd kept on both lines: each CC line is measured with
 *      BC_LVL.  A level above 200 mV means the other end presents Rp, i.e.
 *      it is a source (a PC, a charger).  This port is not its host then,
 *      and no Rp is ever shown.
 *   4. Active check, as a source: the 80 uA Rp on one CC line, the line
 *      compared against 1.6 V and 0.2 V, then the other line.  A sink's Rd
 *      (5.1k) sits at about 0.4 V, an open line goes high, a cable's Ra (1k)
 *      stays under 0.2 V.  CC1 = normal, CC2 = reverse (mainline typec
 *      convention; the USBDP PHY flips its lanes for reverse).  This is
 *      mainline fusb302.c's fusb302_get_src_cc_status() without its toggling
 *      state machine.
 *   5. Software reset again, whatever the result.  If a sink was found on
 *      exactly one line, Rp (80 uA, default USB power) is then presented on
 *      that line only, as a host port should.
 *
 *  The RK I2C master here is polled and stand-alone: the calls come from a
 *  timer and from ExitBootServices, where an I2cDxe on the same bus may be
 *  half way through its own work.  See Fusb302BusOpen.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/Fusb302Lib.h>
#include <Library/TimerLib.h>

#include "Fusb302Internal.h"

#define RKI2C_CON               0x000
#define RKI2C_CLKDIV            0x004
#define RKI2C_MRXADDR           0x008
#define RKI2C_MRXRADDR          0x00c
#define RKI2C_MTXCNT            0x010
#define RKI2C_MRXCNT            0x014
#define RKI2C_IEN               0x018
#define RKI2C_IPD               0x01c
#define RKI2C_TXDATA0           0x100
#define RKI2C_RXDATA0           0x200
#define RKI2C_CON_EN            BIT0
#define RKI2C_CON_MOD_TX        (0U << 1)
#define RKI2C_CON_MOD_TRX       (1U << 1)
#define RKI2C_CON_START         BIT3
#define RKI2C_CON_STOP          BIT4
#define RKI2C_CON_LASTACK       BIT5
#define RKI2C_IPD_MBTF          BIT2
#define RKI2C_IPD_MBRF          BIT3
#define RKI2C_IPD_START         BIT4
#define RKI2C_IPD_STOP          BIT5
#define RKI2C_IPD_NAK           BIT6
#define RKI2C_IPD_ALL           0x7F

#define FUSB302_ADDR            0x22
#define FUSB302_DEVICE_ID       0x01
#define FUSB302_SWITCHES0       0x02
#define FUSB302_SW0_PU_EN2      BIT7
#define FUSB302_SW0_PU_EN1      BIT6
#define FUSB302_SW0_MEAS_CC2    BIT3
#define FUSB302_SW0_MEAS_CC1    BIT2
#define FUSB302_SW0_PDWN2       BIT1
#define FUSB302_SW0_PDWN1       BIT0
#define FUSB302_MEASURE         0x04
#define FUSB302_MDAC_1V6        0x26    // 42 mV steps
#define FUSB302_MDAC_0V2        0x05
#define FUSB302_POWER           0x0B
#define FUSB302_POWER_ALL       0x0F
#define FUSB302_RESET           0x0C
#define FUSB302_RESET_SW        BIT0
#define FUSB302_STATUS0         0x40
#define FUSB302_STATUS0_VBUSOK  BIT7
#define FUSB302_STATUS0_COMP    BIT5
#define FUSB302_STATUS0_BC_LVL  (BIT1 | BIT0)

STATIC
BOOLEAN
RkI2cWait (
  IN UINTN   Base,
  IN UINT32  Bits
  )
{
  UINTN   Us;
  UINT32  Ipd;

  for (Us = 0; Us < 10000; Us++) {
    Ipd = MmioRead32 (Base + RKI2C_IPD);
    if ((Ipd & RKI2C_IPD_NAK) != 0) {
      MmioWrite32 (Base + RKI2C_IPD, RKI2C_IPD_NAK);
      return FALSE;
    }

    if ((Ipd & Bits) != 0) {
      MmioWrite32 (Base + RKI2C_IPD, Bits);
      return TRUE;
    }

    MicroSecondDelay (1);
  }

  return FALSE;
}

STATIC
VOID
RkI2cStop (
  IN UINTN  Base
  )
{
  MmioWrite32 (Base + RKI2C_IPD, RKI2C_IPD_ALL);
  MmioWrite32 (Base + RKI2C_CON, RKI2C_CON_EN | RKI2C_CON_STOP);
  RkI2cWait (Base, RKI2C_IPD_STOP);
  MmioWrite32 (Base + RKI2C_CON, 0);
}

/*
 * A register and up to 30 data bytes in one write (address, register and
 * data fill the controller's 32-byte TXDATA0..7), and up to 32 bytes in one
 * read.  FIFOS (0x43) does not auto-increment, so a burst on it pushes or
 * pops that many FIFO bytes.
 */
BOOLEAN
Fusb302RegWriteBurst (
  IN UINTN        Base,
  IN UINT8        Reg,
  IN CONST UINT8  *Data,
  IN UINTN        Len
  )
{
  UINT8    Buf[32];
  UINTN    N;
  UINTN    Index;
  UINTN    Byte;
  UINT32   Word;
  BOOLEAN  Ok;

  if ((Len == 0) || (Len > 30)) {
    return FALSE;
  }

  Buf[0] = FUSB302_ADDR << 1;
  Buf[1] = Reg;
  for (Index = 0; Index < Len; Index++) {
    Buf[2 + Index] = Data[Index];
  }

  N = Len + 2;
  MmioWrite32 (Base + RKI2C_IPD, RKI2C_IPD_ALL);
  for (Index = 0; Index < N; Index += 4) {
    Word = 0;
    for (Byte = 0; (Byte < 4) && (Index + Byte < N); Byte++) {
      Word |= (UINT32)Buf[Index + Byte] << (8 * Byte);
    }

    MmioWrite32 (Base + RKI2C_TXDATA0 + Index, Word);
  }

  MmioWrite32 (Base + RKI2C_CON, RKI2C_CON_EN | RKI2C_CON_MOD_TX | RKI2C_CON_START);
  Ok = RkI2cWait (Base, RKI2C_IPD_START);
  if (Ok) {
    MmioWrite32 (Base + RKI2C_CON, RKI2C_CON_EN | RKI2C_CON_MOD_TX);
    MmioWrite32 (Base + RKI2C_MTXCNT, (UINT32)N);
    Ok = RkI2cWait (Base, RKI2C_IPD_MBTF);
  }

  RkI2cStop (Base);
  return Ok;
}

BOOLEAN
Fusb302RegReadBurst (
  IN  UINTN  Base,
  IN  UINT8  Reg,
  OUT UINT8  *Data,
  IN  UINTN  Len
  )
{
  UINTN    Index;
  UINT32   Word;
  BOOLEAN  Ok;

  if ((Len == 0) || (Len > 32)) {
    return FALSE;
  }

  MmioWrite32 (Base + RKI2C_IPD, RKI2C_IPD_ALL);
  // Register read: address+W, register, restart, address+R, Len bytes, NAK.
  MmioWrite32 (Base + RKI2C_MRXADDR, BIT24 | (FUSB302_ADDR << 1) | 1);
  MmioWrite32 (Base + RKI2C_MRXRADDR, BIT24 | Reg);
  MmioWrite32 (
    Base + RKI2C_CON,
    RKI2C_CON_EN | RKI2C_CON_MOD_TRX | RKI2C_CON_START | RKI2C_CON_LASTACK
    );
  Ok = RkI2cWait (Base, RKI2C_IPD_START);
  if (Ok) {
    MmioWrite32 (Base + RKI2C_CON, RKI2C_CON_EN | RKI2C_CON_MOD_TRX | RKI2C_CON_LASTACK);
    MmioWrite32 (Base + RKI2C_MRXCNT, (UINT32)Len);
    Ok = RkI2cWait (Base, RKI2C_IPD_MBRF);
    if (Ok) {
      Word = 0;
      for (Index = 0; Index < Len; Index++) {
        if ((Index % 4) == 0) {
          Word = MmioRead32 (Base + RKI2C_RXDATA0 + Index);
        }

        Data[Index] = (UINT8)(Word >> (8 * (Index % 4)));
      }
    }
  }

  RkI2cStop (Base);
  return Ok;
}

BOOLEAN
Fusb302RegWrite (
  IN UINTN  Base,
  IN UINT8  Reg,
  IN UINT8  Val
  )
{
  return Fusb302RegWriteBurst (Base, Reg, &Val, 1);
}

BOOLEAN
Fusb302RegRead (
  IN  UINTN  Base,
  IN  UINT8  Reg,
  OUT UINT8  *Val
  )
{
  return Fusb302RegReadBurst (Base, Reg, Val, 1);
}

/*
 * SCL = clk / (8 * (DIVL + 1 + DIVH + 1)), the low half the longer one.
 */
STATIC
UINT32
RkI2cClkDiv (
  IN UINT32  ClkHz,
  IN UINT32  SclHz
  )
{
  UINT32  Total;
  UINT32  Low;
  UINT32  High;

  Total = (ClkHz + 8 * SclHz - 1) / (8 * SclHz);
  Total = (Total > 2) ? Total - 2 : 0;
  Low   = (Total + 1) / 2;
  High  = Total - Low;
  return (High << 16) | Low;
}

BOOLEAN
Fusb302BusOpen (
  IN  CONST FUSB302_BUS  *Bus,
  IN  UINT32             SclHz,
  OUT FUSB302_BUS_SAVED  *Saved
  )
{
  UINT32  FieldMask;
  UINT32  ClkHz;

  if ((MmioRead32 (Bus->I2cBase + RKI2C_CON) & RKI2C_CON_EN) != 0) {
    return FALSE;
  }

  Saved->ClkSel = 0;
  Saved->ClkDiv = MmioRead32 (Bus->I2cBase + RKI2C_CLKDIV);
  ClkHz         = Bus->ClkHz;
  if (Bus->ClkSelReg != 0) {
    FieldMask     = 3U << Bus->ClkSelShift;
    Saved->ClkSel = MmioRead32 (Bus->ClkSelReg) & FieldMask;
    MmioWrite32 (Bus->ClkSelReg, (FieldMask << 16) | ((UINT32)Bus->ClkSelXin24m << Bus->ClkSelShift));
    ClkHz = 24000000;
  }

  MmioWrite32 (Bus->I2cBase + RKI2C_CLKDIV, RkI2cClkDiv (ClkHz, SclHz));
  // The RK I2C driver enables each event before polling for it; do the same
  // for all of them, and clear them again on the way out so no interrupt is
  // left armed.
  MmioWrite32 (Bus->I2cBase + RKI2C_IEN, RKI2C_IPD_ALL);
  return TRUE;
}

VOID
Fusb302BusClose (
  IN CONST FUSB302_BUS        *Bus,
  IN CONST FUSB302_BUS_SAVED  *Saved
  )
{
  UINT32  FieldMask;

  MmioWrite32 (Bus->I2cBase + RKI2C_IEN, 0);
  MmioWrite32 (Bus->I2cBase + RKI2C_IPD, RKI2C_IPD_ALL);
  MmioWrite32 (Bus->I2cBase + RKI2C_CLKDIV, Saved->ClkDiv);
  // Register reads leave MRXRADDR valid; a TRX read by another driver
  // would then send our register first.  Back to the reset values.
  MmioWrite32 (Bus->I2cBase + RKI2C_MRXADDR, 0);
  MmioWrite32 (Bus->I2cBase + RKI2C_MRXRADDR, 0);
  if (Bus->ClkSelReg != 0) {
    FieldMask = 3U << Bus->ClkSelShift;
    MmioWrite32 (Bus->ClkSelReg, (FieldMask << 16) | Saved->ClkSel);
  }
}

/* BC_LVL of one CC line with Rd kept on both: non-zero = the far end shows Rp. */
STATIC
UINT8
Fusb302SinkBcLvl (
  IN  UINTN    Base,
  IN  UINT8    MeasCc,
  OUT BOOLEAN  *Ok
  )
{
  UINT8  Status0;

  Status0 = 0;
  *Ok     = Fusb302RegWrite (Base, FUSB302_SWITCHES0, FUSB302_SW0_PDWN1 | FUSB302_SW0_PDWN2 | MeasCc);
  MicroSecondDelay (1000);
  *Ok = *Ok && Fusb302RegRead (Base, FUSB302_STATUS0, &Status0);
  return *Ok ? (Status0 & FUSB302_STATUS0_BC_LVL) : 0;
}

/* TRUE when the line reads between the two thresholds, i.e. a sink's Rd. */
STATIC
BOOLEAN
Fusb302CcHasRd (
  IN  UINTN    Base,
  IN  UINT8    PullUpAndMeasure,
  OUT BOOLEAN  *Ok
  )
{
  UINT8  High;
  UINT8  Low;

  High = 0;
  Low  = 0;
  *Ok  = Fusb302RegWrite (Base, FUSB302_SWITCHES0, PullUpAndMeasure) &&
         Fusb302RegWrite (Base, FUSB302_MEASURE, FUSB302_MDAC_1V6);
  MicroSecondDelay (1000);
  *Ok = *Ok && Fusb302RegRead (Base, FUSB302_STATUS0, &High);
  *Ok = *Ok && Fusb302RegWrite (Base, FUSB302_MEASURE, FUSB302_MDAC_0V2);
  MicroSecondDelay (1000);
  *Ok = *Ok && Fusb302RegRead (Base, FUSB302_STATUS0, &Low);
  if (!*Ok) {
    return FALSE;
  }

  // COMP = 1 when the line is above MDAC.
  return ((High & FUSB302_STATUS0_COMP) == 0) && ((Low & FUSB302_STATUS0_COMP) != 0);
}

STATIC
BOOLEAN
Fusb302SoftReset (
  IN UINTN  Base
  )
{
  BOOLEAN  Ok;

  Ok = Fusb302RegWrite (Base, FUSB302_RESET, FUSB302_RESET_SW);
  // 100 us was not enough on CM5-IO: the next access failed, 2026-10-17.
  MicroSecondDelay (10000);
  return Ok;
}

CONST CHAR8 *
EFIAPI
Fusb302PartnerName (
  IN FUSB302_PARTNER  Partner
  )
{
  switch (Partner) {
    case Fusb302NoChip:   return "no FUSB302";
    case Fusb302I2cError: return "i2c error";
    case Fusb302Open:     return "nothing attached";
    case Fusb302Source:   return "source (Rp)";
    case Fusb302Sink:     return "sink (Rd)";
    case Fusb302RdBoth:   return "Rd on both lines";
    case Fusb302Busy:     return "i2c busy";
    default:              return "?";
  }
}

VOID
EFIAPI
Fusb302Probe (
  IN  CONST FUSB302_BUS  *Bus,
  OUT FUSB302_STATE      *State
  )
{
  UINTN              Base;
  FUSB302_BUS_SAVED  Saved;
  BOOLEAN            Ok1;
  BOOLEAN            Ok2;
  BOOLEAN            Cc1;
  BOOLEAN            Cc2;

  Base               = Bus->I2cBase;
  State->Partner     = Fusb302NoChip;
  State->Orientation = Fusb302OrientationUnknown;
  State->DeviceId    = 0;
  State->BcLvlCc1    = 0;
  State->BcLvlCc2    = 0;
  State->RpPresented = FALSE;
  Cc1                = FALSE;
  Cc2                = FALSE;

  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PROBE, &Saved)) {
    State->Partner = Fusb302Busy;
    return;
  }

  if (!Fusb302RegRead (Base, FUSB302_DEVICE_ID, &State->DeviceId)) {
    DEBUG ((DEBUG_ERROR, "%a TypeC: no FUSB302 answering at 0x%02x\n", Bus->Name, FUSB302_ADDR));
    goto Restore;
  }

  State->Partner = Fusb302I2cError;
  if (!(Fusb302SoftReset (Base) &&
        Fusb302RegWrite (Base, FUSB302_POWER, FUSB302_POWER_ALL)))
  {
    goto Done;
  }

  //
  // Passive: is the other end a source?  Rd stays on both lines, so what
  // the partner sees does not change.
  //
  State->BcLvlCc1 = Fusb302SinkBcLvl (Base, FUSB302_SW0_MEAS_CC1, &Ok1);
  State->BcLvlCc2 = Fusb302SinkBcLvl (Base, FUSB302_SW0_MEAS_CC2, &Ok2);
  if (!Ok1 || !Ok2) {
    goto Done;
  }

  if ((State->BcLvlCc1 != 0) || (State->BcLvlCc2 != 0)) {
    DEBUG ((
      DEBUG_INFO,
      "%a TypeC: far end shows Rp (BC_LVL CC1 %u, CC2 %u): a source, not measured as one\n",
      Bus->Name,
      State->BcLvlCc1,
      State->BcLvlCc2
      ));
    State->Partner = Fusb302Source;
    goto Done;
  }

  //
  // Active, as a source.  A measurement that fails on I2C is retried once.
  //
  Cc1 = Fusb302CcHasRd (Base, FUSB302_SW0_PU_EN1 | FUSB302_SW0_MEAS_CC1, &Ok1);
  if (!Ok1) {
    Cc1 = Fusb302CcHasRd (Base, FUSB302_SW0_PU_EN1 | FUSB302_SW0_MEAS_CC1, &Ok1);
  }

  Cc2 = Fusb302CcHasRd (Base, FUSB302_SW0_PU_EN2 | FUSB302_SW0_MEAS_CC2, &Ok2);
  if (!Ok2) {
    Cc2 = Fusb302CcHasRd (Base, FUSB302_SW0_PU_EN2 | FUSB302_SW0_MEAS_CC2, &Ok2);
  }

  if (!Ok1 || !Ok2) {
    State->Partner = Fusb302I2cError;
  } else if (Cc1 && Cc2) {
    State->Partner = Fusb302RdBoth;
  } else if (!Cc1 && !Cc2) {
    State->Partner = Fusb302Open;
  } else {
    State->Partner     = Fusb302Sink;
    State->Orientation = Cc1 ? Fusb302OrientationNormal : Fusb302OrientationReverse;
  }

  DEBUG ((
    DEBUG_INFO,
    "%a TypeC: FUSB302 id 0x%02x, CC1 %a, CC2 %a\n",
    Bus->Name,
    State->DeviceId,
    !Ok1 ? "i2c error" : (Cc1 ? "Rd" : "open"),
    !Ok2 ? "i2c error" : (Cc2 ? "Rd" : "open")
    ));

Done:
  //
  // Back to the power-on state, whatever happened above.  Then, only when a
  // sink was found on exactly one line (never against a source), present Rp
  // on that line, as a host port should.  A failed final reset keeps what
  // was measured but presents no Rp.
  //
  Ok1 = Fusb302SoftReset (Base);
  if (!Ok1) {
    DEBUG ((DEBUG_ERROR, "%a TypeC: FUSB302 final reset failed\n", Bus->Name));
  }

  if (Ok1 && (State->Partner == Fusb302Sink)) {
    if (Fusb302RegWrite (Base, FUSB302_POWER, FUSB302_POWER_ALL) &&
        Fusb302RegWrite (
          Base,
          FUSB302_SWITCHES0,
          (State->Orientation == Fusb302OrientationNormal) ?
          (FUSB302_SW0_PU_EN1 | FUSB302_SW0_MEAS_CC1) : (FUSB302_SW0_PU_EN2 | FUSB302_SW0_MEAS_CC2)
          ))
    {
      State->RpPresented = TRUE;
    } else {
      DEBUG ((DEBUG_ERROR, "%a TypeC: could not present Rp, resetting\n", Bus->Name));
      Fusb302SoftReset (Base);
    }
  }

  DEBUG ((
    DEBUG_INFO,
    "%a TypeC: partner %a, orientation %a; FUSB302 left %a\n",
    Bus->Name,
    Fusb302PartnerName (State->Partner),
    (State->Orientation == Fusb302OrientationNormal) ? "normal (CC1)" :
    (State->Orientation == Fusb302OrientationReverse) ? "flipped (CC2)" : "unknown",
    !State->RpPresented ? "reset (Rd on both lines)" :
    (State->Orientation == Fusb302OrientationNormal) ? "with Rp on CC1" : "with Rp on CC2"
    ));

Restore:
  Fusb302BusClose (Bus, &Saved);
}

BOOLEAN
EFIAPI
Fusb302Reset (
  IN CONST FUSB302_BUS  *Bus
  )
{
  FUSB302_BUS_SAVED  Saved;
  BOOLEAN            Ok;

  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PROBE, &Saved)) {
    return FALSE;
  }

  Ok = Fusb302SoftReset (Bus->I2cBase);
  Fusb302BusClose (Bus, &Saved);
  return Ok;
}

BOOLEAN
EFIAPI
Fusb302SinkEnter (
  IN CONST FUSB302_BUS  *Bus
  )
{
  FUSB302_BUS_SAVED  Saved;
  BOOLEAN            Ok;

  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PROBE, &Saved)) {
    return FALSE;
  }

  Ok = Fusb302SoftReset (Bus->I2cBase) &&
       Fusb302RegWrite (Bus->I2cBase, FUSB302_POWER, FUSB302_POWER_ALL) &&
       Fusb302RegWrite (Bus->I2cBase, FUSB302_SWITCHES0, FUSB302_SW0_PDWN1 | FUSB302_SW0_PDWN2);
  Fusb302BusClose (Bus, &Saved);
  return Ok;
}

BOOLEAN
EFIAPI
Fusb302SinkState (
  IN  CONST FUSB302_BUS    *Bus,
  OUT BOOLEAN              *Attached,
  OUT FUSB302_ORIENTATION  *Orientation
  )
{
  FUSB302_BUS_SAVED  Saved;
  UINT8              Status0;
  UINT8              Cc1;
  UINT8              Cc2;
  BOOLEAN            Ok1;
  BOOLEAN            Ok2;
  BOOLEAN            Ok;

  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PD, &Saved)) {
    return FALSE;
  }

  Status0 = 0;
  Cc1     = Fusb302SinkBcLvl (Bus->I2cBase, FUSB302_SW0_MEAS_CC1, &Ok1);
  Cc2     = Fusb302SinkBcLvl (Bus->I2cBase, FUSB302_SW0_MEAS_CC2, &Ok2);
  Ok      = Ok1 && Ok2 && Fusb302RegRead (Bus->I2cBase, FUSB302_STATUS0, &Status0);
  Fusb302BusClose (Bus, &Saved);
  if (!Ok) {
    return FALSE;
  }

  //
  // The plug has one CC wire: Rp shows on one line only.
  //
  *Attached    = ((Status0 & FUSB302_STATUS0_VBUSOK) != 0) || (Cc1 != 0) || (Cc2 != 0);
  *Orientation = (Cc1 > Cc2) ? Fusb302OrientationNormal :
                 (Cc2 > Cc1) ? Fusb302OrientationReverse : Fusb302OrientationUnknown;
  return TRUE;
}

BOOLEAN
EFIAPI
Fusb302WatchStart (
  IN CONST FUSB302_BUS  *Bus
  )
{
  FUSB302_BUS_SAVED  Saved;
  BOOLEAN            Ok;

  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PROBE, &Saved)) {
    return FALSE;
  }

  Ok = Fusb302SoftReset (Bus->I2cBase) &&
       Fusb302RegWrite (Bus->I2cBase, FUSB302_POWER, FUSB302_POWER_ALL) &&
       Fusb302RegWrite (
         Bus->I2cBase,
         FUSB302_SWITCHES0,
         FUSB302_SW0_PU_EN1 | FUSB302_SW0_PU_EN2 | FUSB302_SW0_MEAS_CC1
         ) &&
       Fusb302RegWrite (Bus->I2cBase, FUSB302_MEASURE, FUSB302_MDAC_1V6);
  Fusb302BusClose (Bus, &Saved);
  return Ok;
}

BOOLEAN
EFIAPI
Fusb302WatchPoll (
  IN  CONST FUSB302_BUS  *Bus,
  OUT UINT8              *Lines
  )
{
  FUSB302_BUS_SAVED  Saved;
  UINT8              St1;
  UINT8              St2;
  BOOLEAN            Ok;
  UINTN              Base;

  *Lines = 0;
  Base   = Bus->I2cBase;
  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PD, &Saved)) {
    return FALSE;
  }

  St1 = FUSB302_STATUS0_COMP;
  St2 = FUSB302_STATUS0_COMP;
  Ok  = Fusb302RegWrite (Base, FUSB302_SWITCHES0, FUSB302_SW0_PU_EN1 | FUSB302_SW0_PU_EN2 | FUSB302_SW0_MEAS_CC1);
  MicroSecondDelay (250);
  Ok = Ok && Fusb302RegRead (Base, FUSB302_STATUS0, &St1);
  Ok = Ok && Fusb302RegWrite (Base, FUSB302_SWITCHES0, FUSB302_SW0_PU_EN1 | FUSB302_SW0_PU_EN2 | FUSB302_SW0_MEAS_CC2);
  MicroSecondDelay (250);
  Ok = Ok && Fusb302RegRead (Base, FUSB302_STATUS0, &St2);
  Fusb302BusClose (Bus, &Saved);
  if (!Ok) {
    return FALSE;
  }

  *Lines = (((St1 & FUSB302_STATUS0_COMP) == 0) ? BIT0 : 0) |
           (((St2 & FUSB302_STATUS0_COMP) == 0) ? BIT1 : 0);
  return TRUE;
}

BOOLEAN
EFIAPI
Fusb302SourcePresent (
  IN  CONST FUSB302_BUS  *Bus,
  OUT BOOLEAN            *Busy
  )
{
  FUSB302_BUS_SAVED  Saved;
  BOOLEAN            Ok1;
  BOOLEAN            Ok2;
  UINT8              Lvl1;
  UINT8              Lvl2;

  *Busy = FALSE;
  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PD, &Saved)) {
    *Busy = TRUE;
    return FALSE;
  }

  Ok1  = Fusb302RegWrite (Bus->I2cBase, FUSB302_POWER, FUSB302_POWER_ALL);
  Lvl1 = Ok1 ? Fusb302SinkBcLvl (Bus->I2cBase, FUSB302_SW0_MEAS_CC1, &Ok1) : 0;
  Lvl2 = Fusb302SinkBcLvl (Bus->I2cBase, FUSB302_SW0_MEAS_CC2, &Ok2);
  // Rd on both lines again, measuring nothing: the probe's end state.
  Fusb302RegWrite (Bus->I2cBase, FUSB302_SWITCHES0, FUSB302_SW0_PDWN1 | FUSB302_SW0_PDWN2);
  Fusb302BusClose (Bus, &Saved);
  return Ok1 && Ok2 && ((Lvl1 != 0) || (Lvl2 != 0));
}

BOOLEAN
EFIAPI
Fusb302SinkPresent (
  IN  CONST FUSB302_BUS  *Bus,
  OUT BOOLEAN            *Busy
  )
{
  FUSB302_BUS_SAVED  Saved;
  UINT8              St0;
  BOOLEAN            Ok;

  *Busy = FALSE;
  if (!Fusb302BusOpen (Bus, FUSB302_I2C_HZ_PD, &Saved)) {
    *Busy = TRUE;
    return TRUE;
  }

  //
  // Our Rp is on the attached line and the measure block on it (the probe
  // and the PD set-up leave it so); only the threshold is moved, so the
  // partner sees nothing.  A sink's Rd holds the line near 0.4 V.
  //
  St0 = FUSB302_STATUS0_COMP;
  Ok  = Fusb302RegWrite (Bus->I2cBase, FUSB302_MEASURE, FUSB302_MDAC_1V6);
  MicroSecondDelay (250);
  Ok = Ok && Fusb302RegRead (Bus->I2cBase, FUSB302_STATUS0, &St0);
  Fusb302BusClose (Bus, &Saved);
  return Ok && ((St0 & FUSB302_STATUS0_COMP) == 0);
}
