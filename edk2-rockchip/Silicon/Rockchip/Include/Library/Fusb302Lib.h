/** @file
 *
 *  An FCS FUSB302 USB-C port controller, polled over a Rockchip I2C master:
 *  which way round the plug is, what the far end is, and DisplayPort Alt
 *  Mode entered by the firmware (a PD 2.0 contract as a 5 V source and DFP,
 *  then the structured VDMs).  SoC independent; the board says where the
 *  chip is (FUSB302_BUS).
 *
 *  Ported from the RK3576 tree (Rk3576Fusb302Lib, edk2-rk3576 branches
 *  usbc-dp and uefi-usbc-dp), which follows mainline Linux tcpm/fusb302.c,
 *  tcpm/tcpm.c and typec/altmodes/displayport.c.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef FUSB302_LIB_H_
#define FUSB302_LIB_H_

#include <Base.h>

//
// Where the chip (7-bit address 0x22) is.  The board muxes the I2C pins
// before any call.  The controller's clock mux and divider and its
// interrupt enables are put back as found after each call, and its
// register-read address (MRXADDR, MRXRADDR) back to 0, so a bus shared
// with an I2cDxe client (RK3588: the RK8602 NPU regulator on I2C1) keeps
// working.  A call made while that controller is in the middle of a
// transfer (CON.EN set) does nothing and says so.
//
typedef struct {
  UINTN          I2cBase;       // RK I2C controller registers
  UINT32         ClkHz;         // functional clock of the controller when ClkSelReg is 0
  UINTN          ClkSelReg;     // optional: CRU CLKSEL register with a clk_i2cN mux to xin24m
  UINT8          ClkSelShift;   // first bit of the 2-bit mux field
  UINT8          ClkSelXin24m;  // mux value that selects xin24m
  CONST CHAR8    *Name;         // board and port, for the log
  //
  // For the alt mode only: the current the port's VBUS switch may give,
  // offered in the one 5 V PDO, and whether the chip's VCONN pins have a
  // supply.
  //
  UINT16         VbusMilliAmps;
  BOOLEAN        VconnSupply;
} FUSB302_BUS;

typedef enum {
  Fusb302OrientationUnknown = 0,
  Fusb302OrientationNormal,      // the far end on CC1
  Fusb302OrientationReverse      // the far end on CC2 (plug flipped)
} FUSB302_ORIENTATION;

typedef enum {
  Fusb302NoChip = 0,  // DEVICE_ID not acknowledged
  Fusb302I2cError,    // the chip answered, a later transfer failed
  Fusb302Open,        // neither line has Rd or Rp: nothing attached
  Fusb302Source,      // the far end shows Rp: a PC, a charger
  Fusb302Sink,        // Rd on exactly one line: a device to be powered
  Fusb302RdBoth,      // Rd on both lines: a debug or audio accessory
  Fusb302Busy         // the I2C controller was busy, nothing done
} FUSB302_PARTNER;

typedef struct {
  FUSB302_PARTNER        Partner;
  FUSB302_ORIENTATION    Orientation;  // Normal/Reverse only for a sink
  UINT8                  DeviceId;
  UINT8                  BcLvlCc1;     // passive check, Rd on both lines
  UINT8                  BcLvlCc2;
  BOOLEAN                RpPresented;  // left with Rp on the attached line
} FUSB302_STATE;

/**
  Measure the CC lines and say what is attached.

  Ends with a software reset (Rd on both lines, the power-on state) or, for
  a sink only, with Rp on the attached line.  Never touches VBUS.
**/
VOID
EFIAPI
Fusb302Probe (
  IN  CONST FUSB302_BUS  *Bus,
  OUT FUSB302_STATE      *State
  );

CONST CHAR8 *
EFIAPI
Fusb302PartnerName (
  IN FUSB302_PARTNER  Partner
  );

/**
  Software reset: the chip back to its power-on state (Rd on both lines,
  everything else off), as a cold boot leaves it.

  @retval FALSE  An I2C failure, or the controller was busy.
**/
BOOLEAN
EFIAPI
Fusb302Reset (
  IN CONST FUSB302_BUS  *Bus
  );

/**
  Reset the chip and leave it presenting Rd on both CC lines, a USB device's
  end of the cable, with its measuring block powered for Fusb302SinkState.
  The caller has turned its own VBUS off.

  @retval FALSE  An I2C failure, or the controller was busy.
**/
BOOLEAN
EFIAPI
Fusb302SinkEnter (
  IN CONST FUSB302_BUS  *Bus
  );

/**
  After Fusb302SinkEnter: whether a source is there (VBUS, or Rp on a line),
  and on which line.  Takes about 3 ms and changes nothing the far end can
  see.

  @retval FALSE  An I2C failure, or the controller was busy: nothing known.
**/
BOOLEAN
EFIAPI
Fusb302SinkState (
  IN  CONST FUSB302_BUS    *Bus,
  OUT BOOLEAN              *Attached,
  OUT FUSB302_ORIENTATION  *Orientation
  );

/**
  Watch for an attach as a source: Rp on both lines, the comparator at
  1.6 V.  A sink's Rd (or a cable's Ra) pulls a line under it.  Cheap to
  poll with Fusb302WatchPoll; Fusb302Probe then says what it was.
**/
BOOLEAN
EFIAPI
Fusb302WatchStart (
  IN CONST FUSB302_BUS  *Bus
  );

/**
  One look at both lines in watch mode.

  @param[out] Lines  BIT0: CC1 under 1.6 V, BIT1: CC2 under 1.6 V.

  @retval FALSE  An I2C failure, or the controller was busy (Lines is 0).
**/
BOOLEAN
EFIAPI
Fusb302WatchPoll (
  IN  CONST FUSB302_BUS  *Bus,
  OUT UINT8              *Lines
  );

/**
  Is a source (Rp on the far end) still there?  For a partner that
  Fusb302Probe called a source, with the chip left reset.

  @retval FALSE  Gone, an I2C failure, or the controller busy (*Busy).
**/
BOOLEAN
EFIAPI
Fusb302SourcePresent (
  IN  CONST FUSB302_BUS  *Bus,
  OUT BOOLEAN            *Busy
  );

//
// DisplayPort Alt Mode.
//
// How far Fusb302DpAltMode got: each step is reached only after the one
// before it succeeded, so the last one names what failed next.
//
typedef enum {
  Fusb302DpStepNone = 0,     // not a sink, or the chip did not answer
  Fusb302DpStepPdInit,       // PD receiver on, no explicit contract
  Fusb302DpStepContract,     // Source_Capabilities, Request, Accept, PS_RDY
  Fusb302DpStepIdentity,     // Discover Identity ACKed, modal operation
  Fusb302DpStepSvid,         // 0xFF01 among the partner's SVIDs
  Fusb302DpStepModes,        // a DisplayPort mode with pins C, D or E
  Fusb302DpStepEntered,      // Enter Mode ACKed
  Fusb302DpStepStatus,       // DP Status Update ACKed
  Fusb302DpStepConfigured    // DP Configure ACKed: the partner's mux is set
} FUSB302_DP_STEP;

typedef VOID (EFIAPI *FUSB302_VBUS_SET)(
  IN BOOLEAN  On
  );

typedef struct {
  FUSB302_DP_STEP    Step;
  BOOLEAN            Configured;   // Step == Fusb302DpStepConfigured
  CHAR8              PinName;      // 'C', 'D', 'E', or '-'
  UINT32             Pin;          // the pin assignment bit configured (UPD_DP_PIN_*), 0 if none
  UINT32             DpLanes;      // 2 for pin D, 4 for C and E, 0 if not configured
  BOOLEAN            Hpd;          // HPD_State from DP Status or an Attention
  BOOLEAN            Vconn;        // VCONN turned on (Ra on the other line)
  BOOLEAN            VbusCycled;   // VBUS was switched off and on again
  UINT32             CapsSent;     // Source_Capabilities transmissions
  UINT32             CapsAcked;    // ... of them acknowledged with GoodCRC
  UINT32             IdHeader;     // Discover Identity's ID header VDO
  UINT32             ModeVdo;      // the DisplayPort capabilities VDO used
  UINT32             StatusVdo;    // the partner's last DP Status
  UINT32             ConfigVdo;    // what DP Configure asked for
  //
  // PD state kept between Fusb302DpAltMode and Fusb302DpService (private).
  //
  BOOLEAN            Cc1;
  BOOLEAN            Contract;
  UINT8              TxId;
  INT8               RxId;
  UINT8              DetachCount;
} FUSB302_DP;

//
// Fusb302DpService results.
//
#define FUSB302_DP_EVENT_HPD_CHANGED  BIT0   // Dp->Hpd changed (an Attention)
#define FUSB302_DP_EVENT_IRQ_HPD      BIT1   // an IRQ_HPD in an Attention
#define FUSB302_DP_EVENT_DETACHED     BIT2   // the attached line went open
#define FUSB302_DP_EVENT_HARD_RESET   BIT3   // the partner sent Hard Reset: the mode is gone
#define FUSB302_DP_EVENT_BUSY         BIT4   // the I2C controller was busy, nothing done
#define FUSB302_DP_EVENT_I2C_ERROR    BIT5

/**
  Negotiate a PD contract as a 5 V source and DFP and enter DisplayPort Alt
  Mode, polled, once.

  Only for a sink found by Fusb302Probe with Rp presented, with the port's
  VBUS already on.  Takes at most about four seconds when the partner does
  not answer, about one second when it has no PD at all.  VbusSet, when
  given, may be called to switch VBUS off for a second and on again, once,
  when the partner acknowledged our capabilities but never sent a Request
  (a sink that gave up on PD before the firmware got here) or sent a Hard
  Reset.

  What is left running: the PD receiver with automatic GoodCRC, so the
  partner's later messages are acknowledged, and VCONN when it was turned
  on.  Fusb302DpService reads and answers them while the firmware runs.

  @param[in]   Bus      Where the chip is.
  @param[in]   State    Fusb302Probe's answer.
  @param[in]   VbusSet  The board's VBUS switch, or NULL.
  @param[out]  Dp       What happened, and the PD state for Fusb302DpService.
**/
VOID
EFIAPI
Fusb302DpAltMode (
  IN  CONST FUSB302_BUS    *Bus,
  IN  CONST FUSB302_STATE  *State,
  IN  FUSB302_VBUS_SET     VbusSet  OPTIONAL,
  OUT FUSB302_DP           *Dp
  );

/**
  After Fusb302DpAltMode: drain the RX FIFO (a few messages at most),
  answer what needs an answer as tcpm.c does in SRC_READY, take the DP
  Status of an Attention, and check that the partner is still attached.

  @return FUSB302_DP_EVENT_* bits.
**/
UINT32
EFIAPI
Fusb302DpService (
  IN     CONST FUSB302_BUS  *Bus,
  IN OUT FUSB302_DP         *Dp
  );

/**
  A sink with Rp presented on one line (Fusb302Probe), with or without the
  alt mode: is it still attached?

  @retval FALSE  The line is open, or an I2C failure.
  @retval TRUE   Still there, or the controller was busy (*Busy).
**/
BOOLEAN
EFIAPI
Fusb302SinkPresent (
  IN  CONST FUSB302_BUS  *Bus,
  OUT BOOLEAN            *Busy
  );

#endif // FUSB302_LIB_H_
