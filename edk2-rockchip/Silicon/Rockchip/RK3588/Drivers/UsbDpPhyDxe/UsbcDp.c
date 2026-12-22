/** @file
 *
 *  A USB-C port behind a USBDP PHY, run by the firmware: plug orientation,
 *  DisplayPort Alt Mode, hot-plug while the firmware runs, and the state
 *  left for the OS.  USBC-DP.md next to this file has the design and the
 *  contract with an OS display driver.
 *
 *  At boot (UsbDpPhyDxe's entry, before the PHY is set up):
 *
 *    1. The board's FUSB302 (UsbcPortLib) measures CC: what is attached and
 *       which way round.
 *    2. A sink: VBUS on, then PD and DisplayPort Alt Mode (Fusb302Lib).
 *       Pin D gives two DP lanes beside USB3, C or E four DP lanes.
 *    3. The PHY's lane mux, DP lane select and AUX polarity follow the
 *       orientation and the lane count (UsbDpTypecMap.h); the SBU bias pins
 *       follow the orientation.  Without a DP partner the port is USB3 plus
 *       two idle DP lanes, as mainline maps it, now in either orientation.
 *    4. The DP controller's HPD comes from the GRF: the partner's HPD with
 *       the alt mode entered, forced low otherwise, so DwDpLib only reports
 *       a DP0 monitor that is really on USB-C.
 *
 *  While the firmware runs (a 200 ms timer from EndOfDxe): a sink plugged
 *  in is negotiated as at boot and the PHY re-mapped; HPD from the
 *  partner's Attentions is copied to the GRF; a detach is noticed.  When a
 *  DP monitor comes or its HPD rises, the gRockchipDisplayHotplugEventGuid
 *  group is signalled and LcdGraphicsOutputDxe lights DP0 with the current
 *  mode.
 *
 *  At ExitBootServices: with the alt mode entered, the FUSB302 is left
 *  as it is (no reset: that would end the PD contract), DP is powered in
 *  the PHY and HPD forced high, for an OS display driver (the RK3576
 *  contract, USBC-DP.md); an OS port driver (rkusbcpd) adopts the PD
 *  session.  Otherwise the GRF HPD bits go back to their reset value, an
 *  idle FUSB302 back to its power-on state and VBUS off.
 *
 *  Every wait is bounded; anything that fails leaves the port as plain USB
 *  with the fixed mapping a board without this code would have.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/Fusb302Lib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UsbcPortLib.h>
#include <UsbDebug.h>
#include <VarStoreData.h>

#include "UsbcDp.h"

#define USBC_POLL_INTERVAL   (200 * 10000)   // 100 ns units: 200 ms
#define USBC_VBUS_ON_US      150000          // a sink's PD controller boots on VBUS
#define USBC_GONE_POLLS      2               // open readings in a row for a detach

typedef enum {
  UsbcPortOff = 0,   // no chip, or an I2C error: never looked at again
  UsbcPortIdle,      // nothing attached; FUSB302 in watch mode
  UsbcPortSource,    // the far end is a source (a PC, a charger)
  UsbcPortSinkUsb,   // a sink without DisplayPort (or the alt mode failed)
  UsbcPortSinkDp     // DisplayPort Alt Mode entered
} USBC_PORT_STATE;

typedef struct {
  UINT32             Id;
  CONST USBC_PORT    *Port;
  USBC_PORT_STATE    State;
  FUSB302_STATE      Probe;
  FUSB302_DP         Dp;
  UDP_TYPEC_MAP      Map;
  UINT8              IgnoreLines;   // watch lines that probed as nothing (a lone Ra)
  UINT8              GoneCount;
  UINT32             Hpd;           // USBDP_PHY_HPD_* last written
  EFI_EVENT          Timer;
  BOOLEAN            InTimer;
} USBC_DP_PORT;

STATIC USBC_DP_PORT  mUsbc;
STATIC EFI_EVENT     mHotplugEvent;
STATIC EFI_EVENT     mEndOfDxeEvent;
STATIC EFI_EVENT     mExitBootServicesEvent;

#if !defined (MDEPKG_NDEBUG)
//
// USBDBG: what the 200 ms timer costs at TPL_CALLBACK, a line every 25
// calls (5 s): calls, the time in them, the longest one and the state it
// ran in.
//
#define USBC_STATS_CALLS  25

STATIC UINT32  mStatCalls;
STATIC UINT64  mStatTotalNs;
STATIC UINT64  mStatMaxNs;
STATIC UINT32  mStatMaxState;
#endif

STATIC
CONST CHAR8 *
StateName (
  IN USBC_PORT_STATE  State
  )
{
  switch (State) {
    case UsbcPortOff:     return "off";
    case UsbcPortIdle:    return "idle";
    case UsbcPortSource:  return "source attached";
    case UsbcPortSinkUsb: return "USB device";
    case UsbcPortSinkDp:  return "DisplayPort";
    default:              return "?";
  }
}

STATIC
VOID
SetHpd (
  IN USBC_DP_PORT  *P,
  IN UINT32        Hpd
  )
{
  if (P->Hpd != Hpd) {
    UsbDpPhySetHpd (P->Id, Hpd);
    P->Hpd = Hpd;
  }
}

STATIC
VOID
SetSbu (
  IN USBC_DP_PORT  *P,
  IN BOOLEAN       Attached
  )
{
  if (P->Port->SbuSet != NULL) {
    if (Attached) {
      P->Port->SbuSet (P->Map.Sbu1Dc != 0, P->Map.Sbu2Dc != 0);
    } else {
      P->Port->SbuSet (FALSE, FALSE);
    }
  }
}

/**
  A timestamped marker around each PHY step of the boot and
  ExitBootServices paths, so a stall shows where it is.
**/
STATIC
VOID
Step (
  IN CONST CHAR8  *What
  )
{
  DEBUG ((
    DEBUG_INFO,
    "UsbcDp %Lu ms: %a\n",
    GetTimeInNanoSecond (GetPerformanceCounter ()) / 1000000,
    What
    ));
}

STATIC
VOID
LogPhy (
  IN USBC_DP_PORT  *P,
  IN CONST CHAR8   *When
  )
{
  UINT32  Pma;
  UINT32  Grf;
  UINT32  Rstn;

  if (!UsbDpPhyDpState (P->Id, &Pma, &Grf, &Rstn)) {
    //
    // DP-only (pin C/E, 4 lanes) or USB3 off: nothing has taken the PHY
    // out of reset yet; the first DP power-on does.  Reading the PMA now
    // would stall the bus.
    //
    DEBUG ((
      DEBUG_INFO,
      "UsbcDp: %a: port %a, %a, %u DP lanes on pads %u/%u%a, USB3 %a; PMA in reset until DP powers on, VO0 GRF 0x%04x\n",
      When,
      StateName (P->State),
      (P->Map.UsbRxPad != 0) ? "flipped" : "normal",
      P->Map.DpLanes,
      P->Map.DpLaneSel[0],
      P->Map.DpLaneSel[1],
      (P->Map.DpLanes == 4) ? " +2" : "",
      P->Map.Usb ? "on" : "off",
      Grf & 0xFFFF
      ));
    return;
  }

  DEBUG ((
    DEBUG_INFO,
    "UsbcDp: %a: port %a, %a, %u DP lanes on pads %u/%u%a, USB3 %a; PMA 0x288 0x%02x, 0x38C 0x%02x, VO0 GRF 0x%04x\n",
    When,
    StateName (P->State),
    (P->Map.UsbRxPad != 0) ? "flipped" : "normal",
    P->Map.DpLanes,
    P->Map.DpLaneSel[0],
    P->Map.DpLaneSel[1],
    (P->Map.DpLanes == 4) ? " +2" : "",
    P->Map.Usb ? "on" : "off",
    Pma & 0xFF,
    Rstn & 0xFF,
    Grf & 0xFFFF
    ));
}

/**
  What Fusb302Probe found, turned into the port state and the lane map:
  VBUS for a sink, then the alt mode.  VbusCycle allows Fusb302DpAltMode
  to switch VBUS off and on once.
**/
STATIC
VOID
Attach (
  IN USBC_DP_PORT  *P,
  IN BOOLEAN       VbusCycle
  )
{
  CONST USBC_PORT  *Port;
  BOOLEAN          Flip;
  UINT32           Lanes;

  Port  = P->Port;
  Flip  = FALSE;
  Lanes = 2;
  ZeroMem (&P->Dp, sizeof (P->Dp));

  Fusb302Probe (&Port->Fusb302, &P->Probe);
  switch (P->Probe.Partner) {
    case Fusb302Sink:
      Flip = (P->Probe.Orientation == Fusb302OrientationReverse);
      if (!Port->VbusGet ()) {
        Port->VbusSet (TRUE);
        MicroSecondDelay (USBC_VBUS_ON_US);
      }

      Fusb302DpAltMode (&Port->Fusb302, &P->Probe, VbusCycle ? Port->VbusSet : NULL, &P->Dp);
      if (P->Dp.Configured && ((P->Dp.DpLanes == 2) || (P->Dp.DpLanes == 4))) {
        Lanes    = P->Dp.DpLanes;
        P->State = UsbcPortSinkDp;
      } else {
        P->State = UsbcPortSinkUsb;
      }

      break;

    case Fusb302Source:
      P->State = UsbcPortSource;
      break;

    case Fusb302Open:
    case Fusb302RdBoth:
    case Fusb302Busy:
      P->State = UsbcPortIdle;
      break;

    default:
      P->State = UsbcPortOff;
      break;
  }

  UdpTypecMap (Flip, Lanes, &P->Map);
  P->GoneCount = 0;
}

STATIC
VOID
SignalHotplug (
  IN CONST CHAR8  *Why
  )
{
  DEBUG ((DEBUG_INFO, "UsbcDp: %a, asking the GOP to look at DP0\n", Why));
  if (mHotplugEvent != NULL) {
    gBS->SignalEvent (mHotplugEvent);
  }
}

STATIC
VOID
GoIdle (
  IN USBC_DP_PORT  *P,
  IN CONST CHAR8   *Why
  )
{
  DEBUG ((DEBUG_INFO, "UsbcDp: %a (%a), port idle\n", Why, StateName (P->State)));
  SetHpd (P, USBDP_PHY_HPD_LOW);
  SetSbu (P, FALSE);
  //
  // Our 5 V off once the sink is gone, so that a charger or a PC plugged
  // in next meets no second source (mainline tcpm, SRC_UNATTACHED).
  //
  if (P->Port->VbusGet ()) {
    P->Port->VbusSet (FALSE);
  }
  P->State       = UsbcPortIdle;
  P->IgnoreLines = 0;
  P->GoneCount   = 0;
  Fusb302WatchStart (&P->Port->Fusb302);
}

STATIC
VOID
EFIAPI
UsbcDpTimer (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  USBC_DP_PORT  *P;
  UINT8         Lines;
  UINT32        Events;
  BOOLEAN       Busy;
  BOOLEAN       There;

 #if !defined (MDEPKG_NDEBUG)
  UINT64           StatStart;
  UINT64           StatNs;
  USBC_PORT_STATE  StatState;
 #endif

  P = &mUsbc;
  if (P->InTimer) {
    return;
  }

 #if !defined (MDEPKG_NDEBUG)
  StatStart = GetTimeInNanoSecond (GetPerformanceCounter ());
  StatState = P->State;
 #endif

  P->InTimer = TRUE;
  switch (P->State) {
    case UsbcPortIdle:
      if (!Fusb302WatchPoll (&P->Port->Fusb302, &Lines)) {
        break;
      }

      if (Lines == 0) {
        P->IgnoreLines = 0;
        break;
      }

      if (Lines == P->IgnoreLines) {
        break;
      }

      DEBUG ((DEBUG_INFO, "UsbcDp: something on CC%a%a, probing\n",
              (Lines & BIT0) ? "1" : "", (Lines & BIT1) ? "2" : ""));
      Attach (P, TRUE);
      if (P->Probe.Partner == Fusb302Busy) {
        break;
      }

      if (P->State == UsbcPortIdle) {
        P->IgnoreLines = Lines;
        Fusb302WatchStart (&P->Port->Fusb302);
        break;
      }

      if (P->State == UsbcPortOff) {
        DEBUG ((DEBUG_ERROR, "UsbcDp: FUSB302 stopped answering, port left alone\n"));
        break;
      }

      UsbDpPhyTypecApply (P->Id, &P->Map);
      if ((P->State == UsbcPortSinkUsb) || (P->State == UsbcPortSinkDp)) {
        SetSbu (P, TRUE);
      }

      if (P->State == UsbcPortSinkDp) {
        SetHpd (P, P->Dp.Hpd ? USBDP_PHY_HPD_HIGH : USBDP_PHY_HPD_LOW);
      }

      LogPhy (P, "hot-plug");
      if ((P->State == UsbcPortSinkDp) && P->Dp.Hpd) {
        SignalHotplug ("DisplayPort monitor plugged in");
      }

      break;

    case UsbcPortSinkDp:
      Events = Fusb302DpService (&P->Port->Fusb302, &P->Dp);
      if ((Events & FUSB302_DP_EVENT_BUSY) != 0) {
        break;
      }

      if ((Events & FUSB302_DP_EVENT_DETACHED) != 0) {
        GoIdle (P, "unplugged");
        break;
      }

      if ((Events & FUSB302_DP_EVENT_HARD_RESET) != 0) {
        // The partner dropped the contract and the mode; start over.
        GoIdle (P, "partner sent Hard Reset");
        break;
      }

      if ((Events & FUSB302_DP_EVENT_HPD_CHANGED) != 0) {
        DEBUG ((DEBUG_INFO, "UsbcDp: partner HPD %a (DP status 0x%08x)\n",
                P->Dp.Hpd ? "high" : "low", P->Dp.StatusVdo));
        SetHpd (P, P->Dp.Hpd ? USBDP_PHY_HPD_HIGH : USBDP_PHY_HPD_LOW);
        if (P->Dp.Hpd) {
          SignalHotplug ("DisplayPort monitor HPD up");
        }
      } else if ((Events & FUSB302_DP_EVENT_IRQ_HPD) != 0) {
        DEBUG ((DEBUG_INFO, "UsbcDp: IRQ_HPD from the partner (DP status 0x%08x), ignored\n", P->Dp.StatusVdo));
      }

      break;

    case UsbcPortSinkUsb:
      There = Fusb302SinkPresent (&P->Port->Fusb302, &Busy);
      if (Busy) {
        break;
      }

      P->GoneCount = There ? 0 : (UINT8)(P->GoneCount + 1);
      if (P->GoneCount >= USBC_GONE_POLLS) {
        GoIdle (P, "unplugged");
      }

      break;

    case UsbcPortSource:
      There = Fusb302SourcePresent (&P->Port->Fusb302, &Busy);
      if (Busy) {
        break;
      }

      P->GoneCount = There ? 0 : (UINT8)(P->GoneCount + 1);
      if (P->GoneCount >= USBC_GONE_POLLS) {
        GoIdle (P, "source unplugged");
      }

      break;

    default:
      break;
  }

 #if !defined (MDEPKG_NDEBUG)
  StatNs = GetTimeInNanoSecond (GetPerformanceCounter ()) - StatStart;
  mStatCalls++;
  mStatTotalNs += StatNs;
  if (StatNs > mStatMaxNs) {
    mStatMaxNs    = StatNs;
    mStatMaxState = StatState;
  }

  if (mStatCalls >= USBC_STATS_CALLS) {
    DEBUG ((
      DEBUG_WARN,
      "USBDBG usbc %Lu ms: %u timer calls, %Lu us in them (avg %Lu us), max %Lu us in state %a, now %a\n",
      (StatStart + StatNs) / 1000000,
      mStatCalls,
      mStatTotalNs / 1000,
      mStatTotalNs / 1000 / mStatCalls,
      mStatMaxNs / 1000,
      StateName ((USBC_PORT_STATE)mStatMaxState),
      StateName (P->State)
      ));
    mStatCalls   = 0;
    mStatTotalNs = 0;
    mStatMaxNs   = 0;
  }

 #endif

  P->InTimer = FALSE;
}

STATIC
VOID
EFIAPI
UsbcDpEndOfDxe (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;

  gBS->CloseEvent (Event);
  if (mUsbc.State == UsbcPortOff) {
    return;
  }

 #if !defined (MDEPKG_NDEBUG)
  if (DebugCodeEnabled () && ((UsbDebugMask () & USB_DEBUG_NO_USBC_POLL) != 0)) {
    DEBUG ((DEBUG_WARN, "USBDBG usbc: UsbDebug bit0, no USB-C timer (port stays %a, no hot-plug)\n", StateName (mUsbc.State)));
    return;
  }

 #endif

  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, UsbcDpTimer, NULL, &mUsbc.Timer);
  if (!EFI_ERROR (Status)) {
    Status = gBS->SetTimer (mUsbc.Timer, TimerPeriodic, USBC_POLL_INTERVAL);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "UsbcDp: no hot-plug timer: %r\n", Status));
  }
}

STATIC
VOID
EFIAPI
UsbcDpExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  USBC_DP_PORT  *P;

  P = &mUsbc;
  if (P->Timer != NULL) {
    gBS->SetTimer (P->Timer, TimerCancel, 0);
  }

  switch (P->State) {
    case UsbcPortSinkDp:
      //
      // The OS display driver's contract (USBC-DP.md): the FUSB302 keeps
      // the contract and the mode (not reset, automatic GoodCRC), DP is
      // powered in the PHY, and HPD is forced high whatever the partner
      // last said; the driver asks the sink over AUX.
      //
      Step ("ExitBootServices, DP power-on in the PHY");
      if (!UsbDpPhyDpPowerOn (P->Id)) {
        DEBUG ((DEBUG_ERROR, "UsbcDp: ExitBootServices: DP did not power up in the PHY\n"));
      }

      UsbDpPhySetHpd (P->Id, USBDP_PHY_HPD_HIGH);
      P->Hpd = USBDP_PHY_HPD_HIGH;
      LogPhy (P, "ExitBootServices, alt mode kept for the OS");
      break;

    case UsbcPortIdle:
      UsbDpPhySetHpd (P->Id, USBDP_PHY_HPD_RELEASED);
      // As a board without this code leaves it: never written.
      Fusb302Reset (&P->Port->Fusb302);
      //
      // VBUS off too: the OS driver (woa-rockchip rkusbcpd, ACPI RKCP0302)
      // starts from a reset chip and an unpowered port, and powers a sink
      // it finds itself.
      //
      if (P->Port->VbusGet ()) {
        P->Port->VbusSet (FALSE);
      }

      DEBUG ((DEBUG_INFO, "UsbcDp: ExitBootServices: port idle, FUSB302 reset, VBUS off\n"));
      break;

    default:
      UsbDpPhySetHpd (P->Id, USBDP_PHY_HPD_RELEASED);
      DEBUG ((DEBUG_INFO, "UsbcDp: ExitBootServices: port %a, left as it is\n", StateName (P->State)));
      break;
  }
}

EFI_STATUS
UsbcDpRelease (
  IN UINT32  Id
  )
{
  USBC_DP_PORT  *P;

  P = &mUsbc;
  if ((P->Port == NULL) || (P->Id != Id)) {
    return EFI_SUCCESS;
  }

  if (P->State == UsbcPortSinkDp) {
    DEBUG ((DEBUG_ERROR, "UsbcDp: DisplayPort runs on the port, not given up\n"));
    return EFI_ACCESS_DENIED;
  }

  DEBUG ((DEBUG_INFO, "UsbcDp: port given up (%a), no more hot-plug until the reset\n", StateName (P->State)));
  if (P->Timer != NULL) {
    gBS->CloseEvent (P->Timer);          // also cancels it
    P->Timer = NULL;
  }

  P->State = UsbcPortOff;
  SetHpd (P, USBDP_PHY_HPD_LOW);
  SetSbu (P, FALSE);
  return EFI_SUCCESS;
}

EFI_STATUS
UsbcDpInit (
  IN UINT32  Id,
  IN UINT32  Usb3State
  )
{
  USBC_DP_PORT  *P;
  EFI_STATUS    Status;

 #if !defined (MDEPKG_NDEBUG)
  UINT64  BootStart;
 #endif

  P = &mUsbc;
  if (!FixedPcdGetBool (PcdUsbcDpSupported) || (PcdGet8 (PcdUsbcDp) == 0) || (P->Port != NULL)) {
    return EFI_UNSUPPORTED;
  }

  P->Port = UsbcPortGet (Id);
  if (P->Port == NULL) {
    return EFI_UNSUPPORTED;
  }

  P->Id  = Id;
  P->Hpd = MAX_UINT32;
  if (P->Port->Init != NULL) {
    P->Port->Init ();
  }

 #if !defined (MDEPKG_NDEBUG)
  BootStart = GetTimeInNanoSecond (GetPerformanceCounter ());
 #endif
  Attach (P, TRUE);
 #if !defined (MDEPKG_NDEBUG)
  DEBUG ((
    DEBUG_WARN,
    "USBDBG usbc %Lu ms: boot probe (and PD if a sink) took %Lu ms, port %a\n",
    GetTimeInNanoSecond (GetPerformanceCounter ()) / 1000000,
    (GetTimeInNanoSecond (GetPerformanceCounter ()) - BootStart) / 1000000,
    StateName (P->State)
    ));
 #endif
  if (P->State == UsbcPortOff) {
    DEBUG ((DEBUG_ERROR, "UsbcDp: %a: FUSB302 not usable (%a), fixed lane mapping\n",
            P->Port->Fusb302.Name, Fusb302PartnerName (P->Probe.Partner)));
    P->Port = NULL;
    return EFI_UNSUPPORTED;
  }

  Step ((P->Map.Usb) ? "PHY set-up (USB3 + DP)" : "PHY set-up (DP only, USB3 port disabled)");
  Status = UsbDpPhyTypecSetup (Id, &P->Map, Usb3State);
  Step ("PHY set-up done");
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "UsbcDp: PHY %u set-up failed: %r\n", Id, Status));
    // The PHY protocol may be half there; do not set it up a second time.
    return EFI_SUCCESS;
  }

  if ((P->State == UsbcPortSinkUsb) || (P->State == UsbcPortSinkDp)) {
    SetSbu (P, TRUE);
  } else {
    SetSbu (P, FALSE);
  }

  SetHpd (P, ((P->State == UsbcPortSinkDp) && P->Dp.Hpd) ? USBDP_PHY_HPD_HIGH : USBDP_PHY_HPD_LOW);
  if (P->State == UsbcPortIdle) {
    Fusb302WatchStart (&P->Port->Fusb302);
  }

  Step ("SBU and HPD set");
  LogPhy (P, "boot");

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  EfiEventEmptyFunction,
                  NULL,
                  &gRockchipDisplayHotplugEventGuid,
                  &mHotplugEvent
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  UsbcDpEndOfDxe,
                  NULL,
                  &gEfiEndOfDxeEventGroupGuid,
                  &mEndOfDxeEvent
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  UsbcDpExitBootServices,
                  NULL,
                  &gEfiEventExitBootServicesGuid,
                  &mExitBootServicesEvent
                  );
  ASSERT_EFI_ERROR (Status);

  return EFI_SUCCESS;
}
