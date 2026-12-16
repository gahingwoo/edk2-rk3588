/** @file
 *
 *  DEBUG builds only (DEBUG_CODE on): print the "UsbDebug" mask
 *  (Include/UsbDebug.h) and run a TPL latency monitor until
 *  ExitBootServices.
 *
 *  The monitor is two periodic 5 ms timers, one at TPL_CALLBACK and one at
 *  TPL_NOTIFY.  A timer callback is late by as long as something at its TPL
 *  or above held the CPU, so the longest gap between two runs says how long
 *  that was:
 *
 *    TPL_CALLBACK gap  everything else at TPL_CALLBACK: USB hot-plug
 *                      enumeration (UsbBusDxe root hub timer), UsbcDp,
 *                      the on-screen keyboard poll, the key repeat timer.
 *    TPL_NOTIFY gap    TPL_NOTIFY and above: the xHCI/EHCI/OHCI interrupt
 *                      transfer polls that carry the keyboard's reports,
 *                      UsbKbDxe's key timer, code with interrupts off.
 *
 *  Every 5 s one line:
 *
 *    USBDBG lat <t> ms: CALLBACK <runs>/<expected> max <us> us @<t> ms
 *      >20ms <n> >100ms <n> | NOTIFY ...
 *
 *  "@<t> ms" is when the longest gap ended, on the same clock as every
 *  other USBDBG line (the generic timer since power-on).
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#include "RK3588DxeFormSetGuid.h"
#include <UsbDebug.h>

#include "UsbDebugMonitor.h"

#if !defined (MDEPKG_NDEBUG)

#define LAT_PERIOD_100NS  (5 * 10000)          // 5 ms
#define LAT_PERIOD_NS     5000000ULL
#define LAT_WINDOW_NS     5000000000ULL        // a line every 5 s

typedef struct {
  EFI_EVENT    Event;
  UINT64       Last;                           // performance counter
  UINT32       Runs;
  UINT64       MaxGapNs;
  UINT64       MaxGapEndNs;
  UINT32       Over20;
  UINT32       Over100;
} LAT_MON;

STATIC LAT_MON  mLatCallback;
STATIC LAT_MON  mLatNotify;
STATIC UINT64   mLatWindowStartNs;

STATIC
UINT64
NowNs (
  VOID
  )
{
  return GetTimeInNanoSecond (GetPerformanceCounter ());
}

STATIC
VOID
LatSample (
  IN OUT LAT_MON  *M
  )
{
  UINT64  Now;
  UINT64  GapNs;

  Now = NowNs ();
  if (M->Last != 0) {
    GapNs = Now - M->Last;
    if (GapNs > M->MaxGapNs) {
      M->MaxGapNs    = GapNs;
      M->MaxGapEndNs = Now;
    }

    if (GapNs > 20000000ULL) {
      M->Over20++;
    }

    if (GapNs > 100000000ULL) {
      M->Over100++;
    }
  }

  M->Last = Now;
  M->Runs++;
}

STATIC
VOID
LatReset (
  IN OUT LAT_MON  *M
  )
{
  M->Runs        = 0;
  M->MaxGapNs    = 0;
  M->MaxGapEndNs = 0;
  M->Over20      = 0;
  M->Over100     = 0;
}

STATIC
VOID
EFIAPI
LatNotifyTimer (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  LatSample (&mLatNotify);
}

STATIC
VOID
EFIAPI
LatCallbackTimer (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  LAT_MON  C;
  LAT_MON  N;
  EFI_TPL  Tpl;
  UINT64   Now;
  UINT64   Window;

  LatSample (&mLatCallback);
  Now = mLatCallback.Last;
  if (mLatWindowStartNs == 0) {
    mLatWindowStartNs = Now;
    return;
  }

  Window = Now - mLatWindowStartNs;
  if (Window < LAT_WINDOW_NS) {
    return;
  }

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  C   = mLatCallback;
  N   = mLatNotify;
  LatReset (&mLatCallback);
  LatReset (&mLatNotify);
  mLatWindowStartNs = Now;
  gBS->RestoreTPL (Tpl);

  DEBUG ((
    DEBUG_WARN,
    "USBDBG lat %Lu ms: CALLBACK %u/%Lu max %Lu us @%Lu ms >20ms %u >100ms %u | NOTIFY %u/%Lu max %Lu us @%Lu ms >20ms %u >100ms %u\n",
    Now / 1000000,
    C.Runs,
    Window / LAT_PERIOD_NS,
    C.MaxGapNs / 1000,
    C.MaxGapEndNs / 1000000,
    C.Over20,
    C.Over100,
    N.Runs,
    Window / LAT_PERIOD_NS,
    N.MaxGapNs / 1000,
    N.MaxGapEndNs / 1000000,
    N.Over20,
    N.Over100
    ));
}

STATIC
VOID
EFIAPI
LatExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->SetTimer (mLatCallback.Event, TimerCancel, 0);
  gBS->SetTimer (mLatNotify.Event, TimerCancel, 0);
}

#endif // !MDEPKG_NDEBUG

/**
  Variable services must be up (called from the variable arch notify).
**/
VOID
EFIAPI
UsbDebugInit (
  VOID
  )
{
 #if !defined (MDEPKG_NDEBUG)
  UINT32      Mask;
  EFI_STATUS  Status;
  EFI_EVENT   Event;

  // A RELEASE build has DEBUG_CODE off: no knobs, no monitor.
  if (!DebugCodeEnabled ()) {
    return;
  }

  Mask = UsbDebugMask ();
  DEBUG ((
    DEBUG_WARN,
    "USBDBG %Lu ms: UsbDebug=0x%x: USB-C poll %a, OSK %a, SuperSpeed EP0 fix (0024) %a, latency monitor %a\n",
    NowNs () / 1000000,
    Mask,
    ((Mask & USB_DEBUG_NO_USBC_POLL) != 0) ? "OFF" : "on",
    ((Mask & USB_DEBUG_NO_OSK) != 0) ? "OFF" : "on",
    ((Mask & USB_DEBUG_NO_SS_EP0_FIX) != 0) ? "OFF" : "on",
    ((Mask & USB_DEBUG_NO_LATENCY) != 0) ? "OFF" : "on"
    ));

  if ((Mask & USB_DEBUG_NO_LATENCY) != 0) {
    return;
  }

  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_NOTIFY, LatNotifyTimer, NULL, &mLatNotify.Event);
  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, LatCallbackTimer, NULL, &mLatCallback.Event);
  }

  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEventEx (
                    EVT_NOTIFY_SIGNAL,
                    TPL_NOTIFY,
                    LatExitBootServices,
                    NULL,
                    &gEfiEventExitBootServicesGuid,
                    &Event
                    );
  }

  if (!EFI_ERROR (Status)) {
    gBS->SetTimer (mLatNotify.Event, TimerPeriodic, LAT_PERIOD_100NS);
    Status = gBS->SetTimer (mLatCallback.Event, TimerPeriodic, LAT_PERIOD_100NS);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "USBDBG: no latency monitor: %r\n", Status));
  }

 #endif
}
