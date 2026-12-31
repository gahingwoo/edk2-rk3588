/** @file
  RK3588Dxe's SdioWifi.c on the host, compiled unchanged with the
  OsHandover.c that undoes it, over made-up pins, clocks, PD_SDIO and RTC.

  With "SDIO Wi-Fi" on, Windows must find the module and its controller ready
  as mainline Linux sets them up. Linux with a device tree must find what was
  there before, and with the option off nothing may be written.

  The hardware here stops the test at what hangs or upsets the real one: a
  controller register read without power, bus or clock, PD_SDIO cut with its
  bus busy, the module switched on without its 32 kHz clock, and any register
  this feature has no business with.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <Guid/Fdt.h>
#include <Protocol/ExitBootServicesOsNotify.h>
#include <Protocol/I2cMaster.h>
#include <Protocol/RockchipI2cMasterProtocol.h>
#include <Soc.h>
#include "Npu.h"
#include "OsHandover.h"
#include "SdioWifi.h"

unsigned int  gOptMode = 3, gOptOn = 1;

/* ------------------------------------------------------------- hardware */

#define CRU     0xFD7C0000u
#define PMU     0xFD8D8000u
#define GPIO0   0xFD8A0000u
#define SEL172  0xFD7C05B0u
#define GATE31  0xFD7C087Cu
#define GATE75  0xFD7C092Cu
#define RST75   0xFD7C0B2Cu

/* the registers SdioWifi.c may write, and which of their bits */
static struct reg { UINT32 addr, mask, value; } R[] = {
  { SEL172, 0x03FC }, { GATE31, 0x0005 }, { GATE75, 0x000F }, { RST75, 0x000E },
  { 0xFD5F8060, 0xFFFF }, { 0xFD5F8064, 0x00FF }, { 0xFD5FA130, 0x0FFF },      /* GPIO3 A: mux, mux, pulls */
  { 0xFD5F0000, 0x000F }, { 0xFD5F0020, 0x0003 }, { GPIO0 + 8, 0x0001 },        /* GPIO0 PA0: mux, pull, direction */
  { 0xFD5F400C, 0x000F }, { 0xFD5F8018, 0x000F }, { 0xFD5F4030, 0x0003 },       /* GPIO0 PD0: mux, mux, pull */
  { GPIO0 + 4, 0x0100 }, { GPIO0 + 0xC, 0x0100 },                               /* GPIO0 PD0: level, direction */
};
#define NREG  (sizeof (R) / sizeof (R[0]))

static UINT32  mReq, mPwr, mMemPwr;          /* requests, the second half of each */
static int     mUp, mIdle, mStuckOff, mStuckBus;
static UINT8   mClkout;
static int     mNoRtc, mWrites, mOnTimes;
static UINTN   mUs, mOnAt;                   /* microseconds, and when the module went on */

static void Die (const char *What, UINTN Address) {
  printf ("FAIL hardware: %s (0x%lx)\n", What, (unsigned long)Address);
  exit (1);
}

static struct reg *Reg (UINTN Address) {
  UINTN  i;

  for (i = 0; i < NREG; i++) {
    if (R[i].addr == Address) {
      return &R[i];
    }
  }
  return NULL;
}
#define V(a)  (Reg (a)->value)

static UINT32 Masked (UINT32 Old, UINT32 Value) {
  return (Old & ~(Value >> 16)) | (Value & (Value >> 16));
}

static int ModuleOn (void) {
  return (V (GPIO0 + 4) & 0x100) && (V (GPIO0 + 0xC) & 0x100) && !(V (0xFD5F400C) & 0xF);
}

UINT32 EFIAPI MmioRead32 (IN UINTN Address) {
  struct reg  *r = Reg (Address);

  if (r != NULL) {
    return r->value;
  }
  if ((Address & ~0xFFFul) == CRU) {
    return 0;                                /* what OsHandover.c notes for the others */
  }
  switch (Address - PMU) {
    case 0x110: return mReq;
    case 0x118: case 0x120: return mIdle ? BIT19 : 0;
    case 0x150: return mPwr;
    case 0x1A4: return mMemPwr;
    case 0x1F4: return mUp ? BIT2 : 0;                              /* chain */
    case 0x1FC: return (mUp && !(mMemPwr & BIT10)) ? 0 : BIT2;      /* memory */
    case 0x290: return mUp ? BIT24 : 0;
    case 0x10C: case 0x14C: case 0x180: case 0x1A0: case 0x1F8: return 0;
  }
  if ((Address >> 16) == 0xFE2D) {
    if (!mUp || mIdle || (V (GATE75) & 0xF) || (V (RST75) & 0xE) || (V (GATE31) & 5)) {
      Die ("controller read without power, bus or clock", Address);
    }
    return 0x5342270A;
  }
  Die ("read of an unknown register", Address);
  return 0;
}

UINT32 EFIAPI MmioWrite32 (IN UINTN Address, IN UINT32 Value) {
  struct reg  *r = Reg (Address);
  int         Was = ModuleOn ();

  mWrites++;
  if (r != NULL) {
    if ((Value >> 16) & ~r->mask) {
      Die ("write of bits that belong to somebody else", Address);
    }
    r->value = Masked (r->value, Value);
    if (!Was && ModuleOn ()) {
      if (!mNoRtc && (mClkout & 0x83) != 0x80) {
        Die ("module switched on without its 32 kHz clock", Address);
      }
      mOnTimes++;
      mOnAt = mUs;
    }
    return Value;
  }
  switch (Address - PMU) {
    case 0x110:
      if ((Value >> 16) != BIT3) { Die ("another domain's request", Address); }
      mReq = Masked (mReq, Value);
      if (mUp && !mStuckBus) { mIdle = (mReq & BIT3) != 0; }
      return Value;
    case 0x150:
      if ((Value >> 16) != BIT10) { Die ("another domain's power", Address); }
      mPwr = Masked (mPwr, Value);
      if (mPwr & BIT10) {
        if (mUp && !mIdle) { Die ("PD_SDIO cut with its bus not idle", Address); }
        mUp = 0;
      } else if (!mStuckOff) {
        mUp = 1;
      }
      return Value;
    case 0x1A4:
      if ((Value >> 16) != BIT10) { Die ("another domain's memory", Address); }
      mMemPwr = Masked (mMemPwr, Value);
      return Value;
  }
  Die ("write to an unknown register", Address);
  return 0;
}

static EFI_STATUS EFIAPI Request (CONST EFI_I2C_MASTER_PROTOCOL *This, UINTN Address, EFI_I2C_REQUEST_PACKET *P, EFI_EVENT Event, EFI_STATUS *Status) {
  EFI_I2C_OPERATION  *Op = P->Operation;

  if (mNoRtc) {
    return EFI_NO_RESPONSE;
  }
  if (Address != 0x51 || Op[0].Flags != 0 || Op[0].Buffer[0] != 0x0D) {
    Die ("not the RTC's CLKOUT register", Address);
  }
  if (P->OperationCount == 2 && Op[0].LengthInBytes == 1 && Op[1].Flags == I2C_FLAG_READ && Op[1].LengthInBytes == 1) {
    Op[1].Buffer[0] = mClkout;
  } else if (P->OperationCount == 1 && Op[0].LengthInBytes == 2) {
    mWrites++;
    mClkout = Op[0].Buffer[1];
  } else {
    Die ("an odd request to the RTC", P->OperationCount);
  }
  return EFI_SUCCESS;
}

/* ----------------------------------------------------------- the firmware */

EFI_GUID  gFdtTableGuid                          = { 1 };
EFI_GUID  gExitBootServicesOsNotifyProtocolGuid  = { 2 };
EFI_GUID  gRockchipI2cMasterProtocolGuid         = { 3 };
EFI_GUID  gEfiI2cMasterProtocolGuid              = { 4 };
EFI_GUID  gRK3588DxeFormSetGuid                  = { 5 };
static VOID                           *mFdt = &mFdt;
static EXIT_BOOT_SERVICES_OS_HANDLER  mHandler;

EFI_STATUS EFIAPI EfiGetSystemConfigurationTable (EFI_GUID *Guid, VOID **Table) { *Table = mFdt; return mFdt ? EFI_SUCCESS : EFI_NOT_FOUND; }
UINTN EFIAPI MicroSecondDelay (UINTN Us) { mUs += Us; return Us; }
VOID EFIAPI NpuRestoreRail (BOOLEAN Final) {}
VOID EFIAPI NpuRestoreRing (VOID) {}

static EFI_STATUS EFIAPI Register (EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL *This, EXIT_BOOT_SERVICES_OS_HANDLER Handler) { mHandler = Handler; return EFI_SUCCESS; }
static EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL  mNotify = { Register, NULL };
static EFI_STATUS EFIAPI Locate (EFI_GUID *Guid, VOID *Registration, VOID **Interface) { *Interface = &mNotify; return EFI_SUCCESS; }

/* I2C2 and I2C6, as the board has them */
static ROCKCHIP_I2C_MASTER_PROTOCOL  mBus[2] = { { 2 }, { 6 } };
static EFI_I2C_MASTER_PROTOCOL       mMaster = { .StartRequest = Request }, mWrong;
static EFI_HANDLE                    mHandles[2] = { &mBus[0], &mBus[1] };
static EFI_STATUS EFIAPI LocateHandles (EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID *Guid, VOID *Key, UINTN *Count, EFI_HANDLE **Buffer) { *Count = 2; *Buffer = mHandles; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI Handle (EFI_HANDLE H, EFI_GUID *Guid, VOID **Interface) {
  *Interface = !memcmp (Guid, &gRockchipI2cMasterProtocolGuid, sizeof (*Guid)) ? H : (H == &mBus[1]) ? (VOID *)&mMaster : (VOID *)&mWrong;
  return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Free (VOID *Buffer) { return EFI_SUCCESS; }
static EFI_BOOT_SERVICES  mBs = { .LocateProtocol = Locate, .LocateHandleBuffer = LocateHandles, .HandleProtocol = Handle, .FreePool = Free };
EFI_BOOT_SERVICES     *gBS = &mBs;
EFI_RUNTIME_SERVICES  *gRT;

/* ----------------------------------------------------------------- scenes */

struct state { UINT32 reg[NREG], pwr, memPwr; int up, idle; UINT8 clkout; };

static struct state State (void) {
  struct state  s;
  UINTN         i;

  memset (&s, 0, sizeof (s));
  for (i = 0; i < NREG; i++) { s.reg[i] = R[i].value; }
  s.pwr = mPwr; s.memPwr = mMemPwr; s.up = mUp; s.idle = mIdle; s.clkout = mClkout;
  return s;
}
static int Same (struct state a, struct state b) { return !memcmp (&a, &b, sizeof (a)); }

/* RK3588NotifyReadyToBoot () in RK3588Dxe.c, the part that is here */
static void ReadyToBoot (void) {
  OsHandoverRecord ();
  SdioWifiPowerOn ();
  OsHandoverRegister ();
}

static void Exit (EXIT_BOOT_SERVICES_OS_TYPE Os) {
  EXIT_BOOT_SERVICES_OS_CONTEXT  Context = { Os, 0, 0 };

  mWrites = 0;
  if (mHandler != NULL) {
    mHandler (&Context);
  }
}

static int mFailed;
static void Check (int Ok, const char *What) {
  printf ("%s   %s\n", Ok ? "ok  " : "FAIL", What);
  mFailed += !Ok;
}

/* Other bits set everywhere: they are not ours and have to stay. */
static void Board (void) {
  UINTN  i;

  for (i = 0; i < NREG; i++) { R[i].value = 0x5555 & ~R[i].mask; }
  mUp = 1; mIdle = 0; mPwr = 0; mReq = 0;
}

static void Ready (void) {
  UINTN  i, Kept = 0;

  Check (mUp && !mIdle && !(V (GATE75) & 0xF) && !(V (RST75) & 0xE), "PD_SDIO on, its bus awake, clocks open, resets released");
  Check ((V (SEL172) & 0x3FC) == 0x200, "card clock from xin24m, undivided");
  Check (V (0xFD5F8060) == 0x2222 && (V (0xFD5F8064) & 0xFF) == 0x22, "D0 to D3, CMD and CLK on GPIO3 PA0 to PA5, function 2");
  Check ((V (0xFD5FA130) & 0xFFF) == 0x3FF, "pulled up, but not CLK");
  Check (!(V (0xFD5F0000) & 0xF) && !(V (GPIO0 + 8) & 1) && (V (0xFD5F0020) & 3) == 1, "wake line an input, pulled down");
  Check (ModuleOn () && mOnTimes == 1 && mUs - mOnAt >= 200000, "module on, once, for 200 ms");
  Check (mNoRtc || (mClkout & 0x83) == 0x80, "32.768 kHz on");
  for (i = 0; i < NREG; i++) { Kept += (R[i].value & ~R[i].mask) == (0x5555 & ~R[i].mask); }
  Check (Kept == NREG, "all other bits as they were");
}

static void SceneWindows (void) {
  struct state  On;

  ReadyToBoot ();
  Ready ();
  On = State ();
  Exit (ExitBootServicesOsWindows);
  Check (mWrites == 0 && Same (On, State ()), "and Windows finds it like that");
}

static void SceneLinux (void) {
  struct state  Before = State ();

  ReadyToBoot ();
  Ready ();
  Exit (ExitBootServicesOsLinux);
  Check (Same (Before, State ()), "Linux finds everything as before");
}

static void Off (void)         { mUp = 0; mIdle = 1; mPwr = BIT10; mReq = BIT3; }
static void SceneOffBefore (void)     { Off (); SceneLinux (); }
static void SceneIdleBefore (void)    { mIdle = 1; mReq = BIT3; SceneLinux (); }
static void SceneClosedBefore (void)  { V (GATE75) |= 0xF; V (RST75) |= 0xE; V (GATE31) |= 5; mClkout = 0x83; SceneLinux (); }
static void SceneClockBefore (void)   { mClkout = 0x80; SceneLinux (); }
static void SceneModuleBefore (void)  { V (GPIO0 + 0xC) |= 0x100; V (GPIO0 + 4) |= 0x100; V (0xFD5F4030) |= 3; mClkout = 0x80; SceneLinux (); }
static void SceneNoRtc (void)         { mNoRtc = 1; SceneLinux (); }

static void SceneNoFdt (void) {
  struct state  On;

  mFdt = NULL;
  ReadyToBoot ();
  On = State ();
  Exit (ExitBootServicesOsLinux);
  Check (mWrites == 0 && Same (On, State ()), "Linux without a device tree keeps it");
}

static void Nothing (void) {
  struct state  Before = State ();

  mWrites = 0;
  ReadyToBoot ();
  Check (mWrites == 0, "nothing written before the start");
  Exit (ExitBootServicesOsLinux);
  Check (mWrites == 0 && Same (Before, State ()), "and nothing after it");
}
static void SceneOption (void) { gOptOn = 0; Nothing (); }
static void SceneFdtMode (void) { gOptMode = 2; Nothing (); }

static void SceneStuckOff (void) {
  struct state  Before;

  Off ();
  Before    = State ();
  mStuckOff = 1;
  ReadyToBoot ();
  Check (!mUp && !ModuleOn (), "PD_SDIO does not come up: the module stays off");
  Exit (ExitBootServicesOsLinux);
  Check (Same (Before, State ()), "and nothing is left asking for it");
}

static void SceneStuckBus (void) {
  Off ();
  ReadyToBoot ();
  Check (mUp && ModuleOn (), "all on");
  mStuckBus = 1;
  Exit (ExitBootServicesOsLinux);
  Check (mUp && !ModuleOn () && !(mReq & BIT3), "its bus does not go idle: PD_SDIO stays on, the module goes off");
}

int main (void) {
  static const struct { const char *Name; void (*Run)(void); } Scenes[] = {
    { "Windows", SceneWindows },
    { "Linux", SceneLinux },
    { "PD_SDIO off before, Linux", SceneOffBefore },
    { "PD_SDIO on with its bus idle before, Linux", SceneIdleBefore },
    { "gates closed, resets asserted, another RTC clock before, Linux", SceneClosedBefore },
    { "RTC clock on before, Linux", SceneClockBefore },
    { "module on before, Linux", SceneModuleBefore },
    { "RTC does not answer", SceneNoRtc },
    { "Linux, no device tree", SceneNoFdt },
    { "option off", SceneOption },
    { "device tree only", SceneFdtMode },
    { "a domain that does not come up", SceneStuckOff },
    { "a bus that does not go idle", SceneStuckBus },
  };
  int  i, Status, Bad = 0;

  Check (FixedPcdGetBool (PcdAcpiSdioWifiSupported) && FixedPcdGet8 (PcdAcpiSdioWifiDefault) == 0, "the board has the option, off by default");
  Bad = mFailed;
  /* one process each: the driver runs once in a start */
  for (i = 0; i < ARRAY_SIZE (Scenes); i++) {
    printf ("%s\n", Scenes[i].Name);
    fflush (stdout);
    if (fork () == 0) {
      mFailed = 0;
      Board ();
      Scenes[i].Run ();
      exit (mFailed != 0);
    }
    wait (&Status);
    Bad += (Status != 0);
  }
  return Bad != 0;
}
