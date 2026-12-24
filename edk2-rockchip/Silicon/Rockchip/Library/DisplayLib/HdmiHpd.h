/** @file
 *
 *  Is there an HDMI sink, from a hot-plug line that may bounce, as plain C
 *  with no EDK2 header so that tests/display-policy-host can check it.
 *
 *  A low line does not mean that there is no monitor: after a restart many
 *  take it low for a while, up to seconds, because the picture went.  Their
 *  EDID can be read all the same, since it is powered from our 5 V.  So a
 *  monitor that answers on DDC is there, whatever the line says.
 *
 *  A cable that is being plugged in, or a monitor that is waking up, raises
 *  the line, drops it and raises it again.  A sink seen once and gone at the
 *  second reading is waited for.  If it does not come back it is not there:
 *  another connector may have a sink, and with none at all "Force Output"
 *  lights HDMI anyway.  A line that was low from the start is not waited
 *  for here; the display driver looks again when no connector has a sink.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef HDMI_HPD_H_
#define HDMI_HPD_H_

#ifndef HPD_INLINE
#ifdef _MSC_VER
#define HPD_INLINE  static __inline
#else
#define HPD_INLINE  static inline
#endif
#endif

#define HPD_SETTLE_MS  2000u   /* how long a lost sink is waited for */
#define HPD_STABLE_MS  200u    /* a sink's own low pulse is 100 ms or more */
#define HPD_STEP_MS    20u

typedef struct {
  int     (*Level)(void *Context);                  /* the line itself */
  void    (*Wait)(void *Context, unsigned int Ms);
  int     (*Answers)(void *Context);                /* an EDID can be read; may be 0 */
  void    *Context;
} HPD_OPS;

#define HPD_ABSENT    0u
#define HPD_PRESENT   1u
#define HPD_RETURNED  2u   /* it was gone and came back */
#define HPD_ANSWERS   3u   /* the line is low, but it answers on DDC */

/*
 * Seen: the line was high at PreInit.
 */
HPD_INLINE unsigned int
HpdDetect (const HPD_OPS *Ops, int Seen)
{
  unsigned int  Ms;
  unsigned int  High;

  if (Ops->Level (Ops->Context)) {
    return HPD_PRESENT;
  }

  if ((Ops->Answers != 0) && Ops->Answers (Ops->Context)) {
    return HPD_ANSWERS;
  }

  if (!Seen) {
    return HPD_ABSENT;
  }

  High = 0;
  for (Ms = 0; Ms < HPD_SETTLE_MS; Ms += HPD_STEP_MS) {
    Ops->Wait (Ops->Context, HPD_STEP_MS);
    High = Ops->Level (Ops->Context) ? High + HPD_STEP_MS : 0;
    if (High >= HPD_STABLE_MS) {
      return HPD_RETURNED;
    }
  }

  return HPD_ABSENT;
}

#endif
