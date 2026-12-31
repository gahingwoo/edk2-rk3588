/** @file
  DwHdmiQpLib.c on the host, compiled unchanged, over two made-up HDMI
  controllers, each with a monitor that has its own SCDC registers.

  Above 340 MHz the monitor must be told that the data is scrambled. One that
  is asleep forgets it while it wakes up, and once stayed black. The firmware
  tells it again: five times while it sets the mode, then from a timer until
  the OS starts.

  Time goes on only in MicroSecondDelay(), and that is where the timers fire,
  in the middle of anything, as on the board. The controller stops the test at
  a transfer inside another one, at an access while its PHY PLL is changed and
  at an access after ExitBootServices.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

/* uboot-env.h, which these include, has its own C library names. */
#define size_t   fw_size_t
#define ssize_t  fw_ssize_t
#define ulong    fw_ulong
#include <Protocol/ExitBootServicesOsNotify.h>
#include <Protocol/RockchipConnectorProtocol.h>
#include <Library/DwHdmiQpLib.h>
#include <Library/UefiBootServicesTableLib.h>
#undef size_t
#undef ssize_t
#undef ulong
#undef strcat
#undef strcmp
#undef strlen
#undef strstr
#undef memcpy
#undef memset
#undef memcmp
#undef sprintf
#undef printf
#undef malloc
#undef free

#define MS     1000ull

static UINT64  mNow;                 /* us */
static int     mOsRuns, mInTimer, mFailed;
static char    mLog[65536];

static void Die (const char *What, int Port) {
  printf ("%sFAIL HDMI%d: %s\n", mLog, Port, What);
  exit (1);
}

/* ------------------------------------------------- controllers, monitors */

static struct port {
  UINT32   reg[0x4000 / 4];
  UINT32   done;                     /* interrupt status */
  int      op;                       /* a transfer is running */
  int      pll;                      /* the PHY PLL is on */
  int      lanes;                    /* the PHY sends */
  /* the monitor */
  int      absent, noReport;
  UINT64   awake;                    /* before: answers, but forgets at `awake` */
  int      woke;
  UINT64   deaf;                     /* no answer on DDC before this */
  UINT8    scdc[256];
  int      transfers, told;
} mPort[2];

static int Locked (struct port *p) {
  return p->lanes && (p->reg[SCRAMB_CONFIG0 / 4] & 1) && (p->scdc[0x20] == 3) && (mNow >= p->awake);
}

static void Wake (struct port *p) {
  if (!p->woke && (mNow >= p->awake)) {
    p->woke = 1;
    p->scdc[0x20] = 0;
  }
}

static struct port *Find (UINTN Address, UINT32 *Offset) {
  int  i;

  for (i = 0; i < 2; i++) {
    UINTN  Base = i ? 0xFDEA0000 : 0xFDE80000;
    if ((Address >= Base) && (Address < Base + 0x4000)) {
      *Offset = Address - Base;
      if (mOsRuns) { Die ("access after ExitBootServices", i); }
      if (!mPort[i].pll) { Die ("access without its PHY PLL", i); }
      return &mPort[i];
    }
  }
  return NULL;
}

UINT32 EFIAPI MmioRead32 (IN UINTN Address) {
  UINT32       Offset;
  struct port  *p = Find (Address, &Offset);

  if (p == NULL) { return 0xFFFFFFFF; }          /* GRF: hot-plug high */
  return (Offset == MAINUNIT_1_INT_STATUS) ? p->done : p->reg[Offset / 4];
}

UINT32 EFIAPI MmioWrite32 (IN UINTN Address, IN UINT32 Value) {
  UINT32       Offset, Slave, Reg;
  struct port  *p = Find (Address, &Offset);

  if (p == NULL) { return Value; }
  if (Offset == MAINUNIT_1_INT_CLEAR) { p->done &= ~Value; return Value; }
  if (Offset == I2CM_INTERFACE_CONTROL0) {
    if (Value & I2CM_WR_MASK) {
      Slave = (Value & I2CM_SLVADDR) >> 5;
      Reg   = (Value & I2CM_ADDR) >> 12;
      p->transfers++;
      Wake (p);
      if ((Slave != 0x54) || p->absent || (mNow < p->deaf)) {
        p->done |= I2CM_NACK_RCVD_IRQ;
      } else {
        if (Value & I2CM_FM_WRITE) {
          p->scdc[Reg] = p->reg[I2CM_INTERFACE_WRDATA_0_3 / 4];
          p->told     += (Reg == 0x20) && (p->scdc[Reg] == 3);
        } else {
          p->reg[I2CM_INTERFACE_RDDATA_0_3 / 4] = (Reg == 0x01) ? 1 : (Reg == 0x21) ? (!p->noReport && Locked (p)) : p->scdc[Reg];
        }
        p->done |= I2CM_OP_DONE_IRQ;
      }
    }
  }
  if (Offset == MAINUNIT_1_INT_MASK_N) {          /* unmasked for one DwHdmiQpI2cXfer() */
    int  On = (Value & I2CM_OP_DONE_MASK_N) != 0;
    if (On && p->op) { Die ("a transfer inside another one", p - mPort); }
    p->op = On;
  }
  p->reg[Offset / 4] = Value;
  return Value;
}

static EFI_STATUS mPllStatus = EFI_SUCCESS;
EFI_STATUS HdptxRopllCmnConfig (struct RockchipHdptxPhyHdmi *Phy, UINT32 BitRate) {
  mPort[Phy->Id].pll = mPort[Phy->Id].lanes = 0;
  MicroSecondDelay (700 * MS);                    /* longer than the timer's period */
  mPort[Phy->Id].pll = !EFI_ERROR (mPllStatus);
  return mPllStatus;
}
EFI_STATUS HdptxRopllTmdsModeConfig (struct RockchipHdptxPhyHdmi *Phy, UINT32 BitRate) { mPort[Phy->Id].lanes = 1; return EFI_SUCCESS; }

/* ----------------------------------------------------------- the firmware */

EFI_GUID  gExitBootServicesOsNotifyProtocolGuid = { 1 };
EFI_GUID  gRockchipConnectorProtocolGuid        = { 2 };

static struct { EFI_EVENT_NOTIFY fn; void *ctx; UINT64 period, due; } mTimer[4];
static int                            mTimers;
static EXIT_BOOT_SERVICES_OS_HANDLER  mHandler;
static ROCKCHIP_CONNECTOR_PROTOCOL    *mConnector[2];
static int                            mConnectors;

UINTN EFIAPI MicroSecondDelay (IN UINTN Us) {
  UINT64  End = mNow + Us;
  int     i;

  while (mNow < End) {
    mNow += MIN (1000, End - mNow);
    for (i = 0; !mInTimer && (i < mTimers); i++) {
      if (mTimer[i].period && (mNow >= mTimer[i].due)) {
        mTimer[i].due = mNow + mTimer[i].period;
        mInTimer = 1;
        mTimer[i].fn (&mTimer[i], mTimer[i].ctx);
        mInTimer = 0;
      }
    }
  }
  return Us;
}

static EFI_STATUS EFIAPI Create (UINT32 Type, EFI_TPL Tpl, EFI_EVENT_NOTIFY Fn, VOID *Ctx, EFI_EVENT *Event) {
  mTimer[mTimers].fn = Fn; mTimer[mTimers].ctx = Ctx;
  *Event = &mTimer[mTimers++];
  return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Set (EFI_EVENT Event, EFI_TIMER_DELAY Type, UINT64 Time) {
  typeof (&mTimer[0])  t = Event;
  t->period = (Type == TimerPeriodic) ? Time / 10 : 0;
  t->due    = mNow + t->period;
  return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Register (EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL *This, EXIT_BOOT_SERVICES_OS_HANDLER Handler) {
  mHandler = Handler;
  return EFI_SUCCESS;
}
static EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL  mNotify = { Register };
static EFI_STATUS EFIAPI Locate (EFI_GUID *Guid, VOID *Registration, VOID **Interface) { *Interface = &mNotify; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI Install (EFI_HANDLE *Handle, ...) {
  VA_LIST  Args;

  VA_START (Args, Handle);
  VA_ARG (Args, EFI_GUID *);
  mConnector[mConnectors++] = VA_ARG (Args, ROCKCHIP_CONNECTOR_PROTOCOL *);
  VA_END (Args);
  return EFI_SUCCESS;
}
static EFI_BOOT_SERVICES  mBs = {
  .LocateProtocol = Locate, .CreateEvent = Create, .SetTimer = Set, .InstallMultipleProtocolInterfaces = Install,
};
EFI_BOOT_SERVICES  *gBS = &mBs;

VOID DwHdmiQpAudioInit (VOID) { }
VOID DwHdmiQpAudioNoteLink (struct DwHdmiQpDevice *Hdmi, DISPLAY_STATE *State, EFI_STATUS Status) { }
VOID EFIAPI HdmiTxIomux (UINT32 Id) { }
UINT64 EFIAPI MultU64x32 (IN UINT64 A, IN UINT32 B) { return A * B; }
EFI_STATUS CheckEdidBlock (UINT8 *Block, UINT8 Index) { return EFI_SUCCESS; }
UINT8 ConvertCeaToHdmiVic (UINT8 Vic) { return 0; }
VOID *EFIAPI CopyMem (VOID *To, CONST VOID *From, UINTN Size) { return memcpy (To, From, Size); }
VOID *EFIAPI ZeroMem (VOID *Buffer, UINTN Size) { return memset (Buffer, 0, Size); }
INTN EFIAPI CompareMem (CONST VOID *A, CONST VOID *B, UINTN Size) { return memcmp (A, B, Size); }
BOOLEAN EFIAPI DebugAssertEnabled (VOID) { return TRUE; }
VOID EFIAPI DebugAssert (CONST CHAR8 *File, UINTN Line, CONST CHAR8 *What) { Die (What, -1); }
BOOLEAN EFIAPI DebugPrintEnabled (VOID) { return TRUE; }
BOOLEAN EFIAPI DebugPrintLevelEnabled (CONST UINTN Level) { return (Level & 0x80000047) != 0; }
VOID EFIAPI DebugPrint (UINTN Level, CONST CHAR8 *Format, ...) {
  VA_LIST  Args;
  UINT32   Id, Try, Ms;

  if (strstr (Format, "scrambling:") == NULL) {
    if (Level == DEBUG_ERROR) { strcat (mLog, "error\n"); }
    return;
  }
  VA_START (Args, Format);
  Id = VA_ARG (Args, UINT32);
  Try = Ms = 0;
  if (strstr (Format, "%u ms") || strstr (Format, "tries")) { Try = VA_ARG (Args, UINT32); }
  if (strstr (Format, "%u ms")) { Ms = VA_ARG (Args, UINT32); }
  VA_END (Args);
  sprintf (mLog + strlen (mLog), Format, Id, Try, Ms);
}

/* ----------------------------------------------------------------- scenes */

static DISPLAY_STATE  mState[2];

static void Enable (int Port, UINT32 Khz, int Scdc) {
  CONNECTOR_STATE  *c = &mState[Port].ConnectorState;

  c->DisplayMode.Clock                 = Khz;
  c->SinkInfo.IsHdmi                   = TRUE;
  c->SinkInfo.HdmiInfo.ScdcSupported   = Scdc;
  c->SinkInfo.HdmiInfo.Hdmi20Supported = Scdc;
  mConnector[Port]->Enable (mConnector[Port], &mState[Port]);
}

static void ExitBootServices (EXIT_BOOT_SERVICES_OS_TYPE Os) {
  EXIT_BOOT_SERVICES_OS_CONTEXT  Context = { Os };

  mHandler (&Context);
  mOsRuns = 1;
  MicroSecondDelay (5000 * MS);
}

static void Check (int Ok, const char *What) {
  printf ("%s   %s\n", Ok ? "ok  " : "FAIL", What);
  mFailed += !Ok;
}
#define LOG(Text)   (strstr (mLog, Text) != NULL)
#define QUIET()     (mLog[0] = 0)

static void Awake (void) {
  Enable (0, 594000, 1);
  Check (Locked (&mPort[0]) && !strcmp (mLog, "HDMI0: scrambling: sink locked, try 1, 20 ms\n"), "told once, locked at the first look");
  QUIET ();
  MicroSecondDelay (5000 * MS);
  Check (mPort[0].told == 1 && !mLog[0], "the timer only looks");
  ExitBootServices (ExitBootServicesOsWindows);
}

/* Another transfer on the watched output, long enough for the timer to come. */
static void Busy (void) {
  Enable (0, 594000, 1);
  mConnector[0]->GetEdid (mConnector[0], &mState[0]);
  Check (mPort[0].told == 1, "the timer keeps off while the EDID is read");
}

static void Asleep (void) {
  mPort[1].awake = 1300 * MS;                     /* in the second of the five tries */
  Enable (1, 594000, 1);
  Check (Locked (&mPort[1]) && LOG ("HDMI1: scrambling: sink locked, try 4, 20 ms\n"), "locked within the five tries");
  ExitBootServices (ExitBootServicesOsLinux);
}

static void FastAsleep (void) {
  mPort[0].awake = 4000 * MS;
  Enable (0, 594000, 1);
  Check (!Locked (&mPort[0]) && LOG ("HDMI0: scrambling: sink not locked after 5 tries\n"), "the five tries fail");
  MicroSecondDelay (5000 * MS);
  Check (Locked (&mPort[0]) && LOG ("HDMI0: scrambling: sink lost it, telling it again\n") && LOG ("HDMI0: scrambling: sink locked again\n"), "the timer brings the picture back");
  ExitBootServices (ExitBootServicesOsLinux);
}

static void Deaf (void) {                         /* no answer at all while it wakes up */
  mPort[0].awake = mPort[0].deaf = 6000 * MS;
  Enable (0, 594000, 1);
  QUIET ();
  MicroSecondDelay (5000 * MS);
  Check (Locked (&mPort[0]) && !LOG ("error"), "found by the timer, no error lines meanwhile");
}

static void Both (void) {
  Enable (0, 594000, 1);
  mPort[1].awake = 6000 * MS;
  Enable (1, 594000, 1);                          /* HDMI0's timer runs in between */
  Check (Locked (&mPort[0]) && !Locked (&mPort[1]), "HDMI1 set up while HDMI0 is watched");
  QUIET ();
  mPort[0].scdc[0x20] = 0;                        /* switched off and on */
  MicroSecondDelay (6000 * MS);
  Check (Locked (&mPort[0]) && Locked (&mPort[1]) && LOG ("HDMI0: scrambling: sink locked again\n") && LOG ("HDMI1: scrambling: sink locked again\n"), "both are told again, each on its own");
  Enable (1, 148500, 1);
  QUIET ();
  mPort[0].scdc[0x20] = 0;
  mPort[1].transfers  = 0;
  MicroSecondDelay (3000 * MS);
  Check (Locked (&mPort[0]) && mPort[1].transfers == 0 && mPort[1].scdc[0x20] == 0, "HDMI1 at 1080p is left alone, HDMI0 is not");
  ExitBootServices (ExitBootServicesOsUnknown);
}

static void Again (void) {
  int  i;

  for (i = 0; i < 20; i++) {
    Enable (0, 594000, 1);
    MicroSecondDelay (i * 37 * MS);
  }
  Check (Locked (&mPort[0]) && mTimers == 1, "modes set again and again, one timer");
  mPllStatus = EFI_DEVICE_ERROR;
  Enable (0, 594000, 1);
  MicroSecondDelay (3000 * MS);
  Check (1, "a PHY that does not lock is not touched by the timer");
}

static void NoReport (void) {
  mPort[0].noReport = 1;
  Enable (0, 594000, 1);
  MicroSecondDelay (60000 * MS);
  Check (mPort[0].told == 1 + 5 + 60, "a monitor that never reports the lock is told for 30 s and no longer");
}

static void NoScdc (void) {
  mPort[0].absent = 1;
  Enable (0, 594000, 0);
  mPort[0].transfers = 0;
  MicroSecondDelay (3000 * MS);
  Check (mPort[0].transfers == 0 && !LOG ("scrambling"), "a monitor without SCDC is neither waited for nor watched");
}

int main (void) {
  static const struct { const char *Name; void (*Run)(void); } Scenes[] = {
    { "awake", Awake },
    { "asleep, HDMI1", Asleep },
    { "fast asleep", FastAsleep },
    { "does not answer while it wakes up", Deaf },
    { "two monitors", Both },
    { "a transfer on the watched output", Busy },
    { "many modes", Again },
    { "no lock reported", NoReport },
    { "no SCDC", NoScdc },
  };
  int  i, Status, Bad = 0;

  for (i = 0; i < ARRAY_SIZE (Scenes); i++) {
    printf ("%s\n", Scenes[i].Name);
    fflush (stdout);
    if (fork () == 0) {
      mPort[0].pll = mPort[1].pll = 1;
      mPort[0].woke = mPort[1].woke = 0;
      DwHdmiQpInitHdmi (NULL, NULL);
      mConnector[0]->Preinit (mConnector[0], &mState[0]);
      mConnector[1]->Preinit (mConnector[1], &mState[1]);
      Scenes[i].Run ();
      if (mFailed) { printf ("%s", mLog); }
      exit (mFailed != 0);
    }
    wait (&Status);
    if (Status & 0x7F) { printf ("FAIL   signal %d\n", Status & 0x7F); }
    Bad += (Status != 0);
  }
  return Bad != 0;
}
