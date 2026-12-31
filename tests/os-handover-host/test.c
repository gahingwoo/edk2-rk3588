/** @file
  RK3588Dxe's OsHandover.c on the host, with the four files whose work it
  undoes (Gpu.c, Npu.c, Vdec.c, Venc.c), all compiled unchanged, over a
  made-up PMU, CRU and NPU rail.

  With "Config Table Mode" = Both, Linux with a device tree once got the NPU
  and the video decoder switched on, and started without a picture. It must
  find what was there before; Windows must find them on, as ever.

  The hardware here stops the test at what hangs the real one: a domain cut
  with one below it on or its bus not idle, a rail off under a domain, a
  register of a block without power.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <Guid/Fdt.h>
#include <Protocol/ArmScmi.h>
#include <Protocol/ArmScmiClockProtocol.h>
#include <Protocol/ExitBootServicesOsNotify.h>
#include <Protocol/Rk860xRegulator.h>
#include <Library/CruLib.h>
#include <Soc.h>
#include "Gpu.h"
#include "Npu.h"
#include "OsHandover.h"
#include "SdioWifi.h"
#include "Vdec.h"
#include "Venc.h"

unsigned int  gOptMode = 3, gOptOn = 1;

/* ------------------------------------------------------------- hardware */

#define PMU  0xFD8D8000u
#define CRU  0xFD7C0000u
#define GRF  0xFD5A2000u

static UINT32  mCru[0x400], mGrf[0x40];
static UINT32  mPwr, mReq, mMemPwr;      /* requests */
static UINT32  mUp, mIdle;               /* domains on, by index; bus idle bits */
static int     mStuckOff = -1;           /* a domain that does not come up */
static UINT32  mStuckBus;                /* a bus that does not go idle */
static UINT32  mRailUv;
static int     mRailOn, mWrites, mLinux;

/* index = bit in PWR, as in pm-domains.c; up: the domains above it */
enum { GPU, NPU, VCODEC, NPUTOP, NPU1, NPU2, VENC0, VENC1, RKVDEC0, RKVDEC1, VDPU, RGA30, AV1, N };
#define B(x)  (1u << (x))
static const struct { const char *name; UINT32 above, repair, mem, idle; } D[N] = {
  [GPU]     = { "gpu",     0,                   BIT1,  0,     BIT0 },
  [NPU]     = { "npu",     0,                   0,     0,     0    },
  [VCODEC]  = { "vcodec",  0,                   0,     0,     0    },
  [NPUTOP]  = { "nputop",  B (NPU),             BIT2,  BIT11, BIT1 },
  [NPU1]    = { "npu1",    B (NPUTOP),          BIT3,  BIT12, BIT2 },
  [NPU2]    = { "npu2",    B (NPUTOP),          BIT4,  BIT13, BIT3 },
  [VENC0]   = { "venc0",   B (VCODEC),          BIT5,  BIT14, BIT4 },
  [VENC1]   = { "venc1",   B (VENC0),           BIT6,  BIT15, BIT5 },
  [RKVDEC0] = { "rkvdec0", B (VCODEC) | B (VDPU), BIT7,  BIT16, BIT6 },
  [RKVDEC1] = { "rkvdec1", B (VCODEC) | B (VDPU), BIT8,  BIT17, BIT7 },
  [VDPU]    = { "vdpu",    0,                   BIT9,  BIT18, BIT8 },
  [RGA30]   = { "rga30",   B (VDPU),            BIT10, BIT19, 0    },
  [AV1]     = { "av1",     B (VDPU),            BIT11, BIT20, BIT9 },
};
#define NPU_ALL  (B (NPUTOP) | B (NPU1) | B (NPU2))

static void Die (const char *What, const char *Who) {
  printf ("FAIL hardware: %s (%s)\n", What, Who);
  exit (1);
}

static UINT32 Masked (UINT32 Old, UINT32 Value) {
  return (Old & ~(Value >> 16)) | (Value & (Value >> 16));
}

static void Power (UINT32 New) {
  int  i, j;

  for (i = 0; i < N; i++) {
    if (!((New ^ mPwr) & B (i))) {
      continue;
    }
    if (New & B (i)) {                                          /* off */
      if (!(mUp & B (i))) {
        continue;
      }
      for (j = 0; j < N; j++) {
        if ((mUp & B (j)) && (D[j].above & B (i))) {
          Die ("cut with a domain below it on", D[i].name);
        }
      }
      if ((mIdle & D[i].idle) != D[i].idle) {
        Die ("cut with its bus not idle", D[i].name);
      }
      mUp &= ~B (i);
    } else if (i != mStuckOff) {                                /* on */
      if ((mUp & D[i].above) != D[i].above) {
        Die ("on below a domain that is off", D[i].name);
      }
      if ((NPU_ALL & B (i)) && !mRailOn) {
        Die ("on without its rail", D[i].name);
      }
      mUp |= B (i);
    }
  }
  mPwr = New;
}

UINT32 EFIAPI MmioRead32 (IN UINTN Address) {
  UINT32  Value = 0;
  int     i;

  if ((Address & ~0xFFFul) == CRU) {
    return mCru[(Address - CRU) / 4];
  }
  if ((Address & ~0xFFul) == GRF) {
    if (!(mUp & B (NPUTOP)) || (mCru[(0x800 + 29 * 4) / 4] & BIT13)) {
      Die ("NPU GRF without power or clock", "read");
    }
    /* the ring counts once it and the counter are on */
    return (Address - GRF == 0x50) ? ((mGrf[3] & 3) == 3 ? 1100 : 0) : mGrf[(Address - GRF) / 4];
  }
  switch (Address - PMU) {
    case 0x10C: return mReq;
    case 0x118: return mIdle;
    case 0x120: return mIdle;
    case 0x14C: return mPwr;
    case 0x1A0: return mMemPwr;
    case 0x180:
      for (i = 0; i < N; i++) { Value |= (mUp & B (i)) ? 0 : B (i); }
      return Value;
    case 0x1F0:
      for (i = 0; i < N; i++) { Value |= (mUp & B (i)) ? D[i].mem : 0; }
      return Value;
    case 0x1F8:
      for (i = 0; i < N; i++) { Value |= ((mUp & B (i)) && !(mMemPwr & B (i))) ? 0 : D[i].mem; }
      return Value;
    case 0x290:
      for (i = 0; i < N; i++) { Value |= (mUp & B (i)) ? D[i].repair : 0; }
      return Value;
  }
  /* the blocks */
  if ((Address >> 16) == 0xFDAB) { i = NPUTOP; }
  else if ((Address >> 16) == 0xFDAC) { i = NPU1; }
  else if ((Address >> 16) == 0xFDAD) { i = NPU2; }
  else if ((Address >> 12) == 0xFDC38) { i = RKVDEC0; }
  else if ((Address >> 12) == 0xFDC40) { i = RKVDEC1; }
  else if ((Address >> 12) == 0xFDC70 || (Address >> 12) == 0xFDCA0) { i = AV1; }
  else if ((Address >> 16) == 0xFDBD) { i = VENC0; }
  else { Die ("read of an unknown register", "?"); }
  if (!(mUp & B (i)) || (mIdle & D[i].idle)) {
    Die ("read of a block without power or bus", D[i].name);
  }
  return 0;
}

UINT32 EFIAPI MmioWrite32 (IN UINTN Address, IN UINT32 Value) {
  UINT32  Bits;
  int     i;

  mWrites++;
  if ((Address & ~0xFFFul) == CRU) {
    i = (Address - CRU) / 4;
    mCru[i] = Masked (mCru[i], Value);
    return Value;
  }
  if ((Address & ~0xFFul) == GRF) {
    MmioRead32 (GRF);
    i = (Address - GRF) / 4;
    mGrf[i] = (i <= 4) ? Masked (mGrf[i], Value) : Value;
    return Value;
  }
  switch (Address - PMU) {
    case 0x10C:
      mReq = Masked (mReq, Value);
      for (i = 0; i < N; i++) {
        Bits = D[i].idle & (Value >> 16) & ~mStuckBus;
        if ((mUp & B (i)) && Bits) {
          mIdle = (mIdle & ~Bits) | (mReq & Bits);
        }
      }
      return Value;
    case 0x14C: Power (Masked (mPwr, Value)); return Value;
    case 0x1A0: mMemPwr = Masked (mMemPwr, Value); return Value;
  }
  Die ("write to an unknown register", "?");
  return 0;
}

static EFI_STATUS EFIAPI RailGetVoltage (CONST RK860X_REGULATOR_PROTOCOL *This, UINT32 *Uv, BOOLEAN Suspend) { *Uv = mRailUv; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI RailSetVoltage (CONST RK860X_REGULATOR_PROTOCOL *This, UINT32 Uv, BOOLEAN Suspend) { mWrites++; mRailUv = Uv; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI RailGetEnable (CONST RK860X_REGULATOR_PROTOCOL *This, BOOLEAN *On, BOOLEAN Suspend) { *On = mRailOn ? 0x80 : 0; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI RailSetEnable (CONST RK860X_REGULATOR_PROTOCOL *This, BOOLEAN On, BOOLEAN Suspend) {
  mWrites++;
  if (!On && (mUp & NPU_ALL)) {
    Die ("off under an NPU domain", "vdd_npu_s0");
  }
  mRailOn = On;
  return EFI_SUCCESS;
}

static RK860X_REGULATOR_PROTOCOL  mReg = { RailGetVoltage, RailSetVoltage, RailGetEnable, RailSetEnable, { 0 }, { 0 }, 6, 0 };

/* ----------------------------------------------------------- the firmware */

EFI_GUID  gFdtTableGuid                          = { 1 };
EFI_GUID  gExitBootServicesOsNotifyProtocolGuid  = { 2 };
EFI_GUID  gRk860xRegulatorProtocolGuid           = { 3 };
EFI_GUID  gRK3588DxeFormSetGuid                  = { 4 };
static VOID                           *mFdt = &mFdt;
static EXIT_BOOT_SERVICES_OS_HANDLER  mHandler;

EFI_STATUS EFIAPI EfiGetSystemConfigurationTable (EFI_GUID *Guid, VOID **Table) { *Table = mFdt; return mFdt ? EFI_SUCCESS : EFI_NOT_FOUND; }
UINTN EFIAPI MicroSecondDelay (UINTN Us) { return Us; }
BOOLEAN EFIAPI TsadcArmTshut (VOID) { return TRUE; }
UINT32 HAL_CRU_ClkGetFreq (uint32_t Clock) { return Clock == PLL_CPLL ? 1500000000 : 1188000000; }
EFI_STATUS EFIAPI OtpRead (UINT16 Offset, UINT16 Length, UINT8 *Data) {
  memset (Data, 0, Length);
  if (Offset == 2) { Data[0] = 0x35; Data[1] = 0x88; }
  return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI Register (EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL *This, EXIT_BOOT_SERVICES_OS_HANDLER Handler) { mHandler = Handler; return EFI_SUCCESS; }
static EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL  mNotify = { Register, NULL };

static EFI_STATUS EFIAPI RateGet (SCMI_CLOCK_PROTOCOL *This, UINT32 Id, UINT64 *Rate) { *Rate = 300000000; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI RateSet (SCMI_CLOCK_PROTOCOL *This, UINT32 Id, UINT64 Rate) { return EFI_SUCCESS; }
static SCMI_CLOCK_PROTOCOL  mScmi;

static EFI_STATUS EFIAPI Locate (EFI_GUID *Guid, VOID *Registration, VOID **Interface) {
  *Interface = !memcmp (Guid, &gExitBootServicesOsNotifyProtocolGuid, sizeof (*Guid)) ? (VOID *)&mNotify : (VOID *)&mScmi;
  return EFI_SUCCESS;
}
static EFI_HANDLE  mHandles[1];
static EFI_STATUS EFIAPI LocateHandles (EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID *Guid, VOID *Key, UINTN *Count, EFI_HANDLE **Buffer) { *Count = 1; *Buffer = mHandles; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI Handle (EFI_HANDLE H, EFI_GUID *Guid, VOID **Interface) { *Interface = &mReg; return EFI_SUCCESS; }
static EFI_STATUS EFIAPI Free (VOID *Buffer) { return EFI_SUCCESS; }
static EFI_STATUS EFIAPI Stall (UINTN Us) { return EFI_SUCCESS; }
static EFI_BOOT_SERVICES  mBs;
EFI_BOOT_SERVICES     *gBS = &mBs;
EFI_RUNTIME_SERVICES  *gRT;

/* ----------------------------------------------------------------- scenes */

struct state { UINT32 cru[0x400], ring[4], pwr, req, memPwr, up, idle, uv; int rail; };

static struct state State (void) {
  struct state  s;

  memset (&s, 0, sizeof (s));
  memcpy (s.cru, mCru, sizeof (mCru));
  if (mUp & B (NPUTOP)) {
    memcpy (s.ring, &mGrf[3], sizeof (s.ring));
  }
  s.pwr = mPwr; s.req = mReq; s.memPwr = mMemPwr; s.up = mUp; s.idle = mIdle; s.uv = mRailUv; s.rail = mRailOn;
  return s;
}

/* RK3588NotifyReadyToBoot () in RK3588Dxe.c */
static void ReadyToBoot (void) {
  OsHandoverRecord ();
  GpuPowerOn ();
  NpuPowerOn ();
  VdecPowerOn ();
  VencPowerOn ();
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

static int Same (struct state a, struct state b) {
  return !memcmp (&a, &b, sizeof (a));
}

#define ON_WITH_OPTIONS  (B (GPU) | B (NPU) | NPU_ALL | B (VCODEC) | B (VDPU) | B (RKVDEC0) | B (RKVDEC1) | B (AV1) | B (VENC0))

/* The TaishanPi 4M after a reset: PD_NPU and PD_VCODEC on, what is below
 * them off with the bus idle, the clocks open, the rail on. */
static void Board (void) {
  mUp   = B (NPU) | B (VCODEC);
  mPwr  = 0x1FFF & ~mUp;
  mReq  = mIdle = 0x3FF;
  mRailUv = 800000; mRailOn = 1;
  mCru[(0x300 + 73 * 4) / 4]  = 0x7C04;
  mCru[(0x300 + 74 * 4) / 4]  = 0x1010;
  mCru[(0x300 + 89 * 4) / 4]  = 0x8000;
  mCru[(0x300 + 102 * 4) / 4] = 0x1234;
  mGrf[5] = 0x18;
}

static void OnBoard (void) {                 /* everything on before */
  int  i;

  Board ();
  mUp  = ON_WITH_OPTIONS;
  mPwr = 0x1FFF & ~mUp;
  mReq = mIdle = BIT5;                       /* venc1 */
  mRailUv = 900000;
  mGrf[3] = 0x0203; mGrf[4] = 9; mGrf[6] = 0x40000;
  mCru[(0x300 + 74 * 4) / 4] = 0x1011;       /* the NPU on its ring */
  for (i = 0; i < 0x400; i++) { mCru[i] ^= (i == (0x800 + 66 * 4) / 4) ? 4 : 0; }
}

static void SceneLinux (void) {
  struct state  Before = State ();

  ReadyToBoot ();
  Check ((mUp & ON_WITH_OPTIONS) == ON_WITH_OPTIONS && mRailUv == 850000, "after ReadyToBoot all of it is on, the rail at 850 mV");
  Exit (ExitBootServicesOsLinux);
  Check (Same (Before, State ()), "Linux finds everything as before");
}

static void SceneRailOff (void) {
  mRailOn = 0; mRailUv = 643750;
  SceneLinux ();
}

static void Scene4MGpuOn (void) {
  mUp |= B (GPU); mPwr &= ~B (GPU); mReq &= ~BIT0; mIdle &= ~BIT0;
  SceneLinux ();
}

static void SceneClosed (void) {             /* gates closed, resets asserted before */
  mCru[(0x800 + 40 * 4) / 4] = 0x3FF; mCru[(0x800 + 29 * 4) / 4] = 0x2017;
  mCru[(0xA00 + 41 * 4) / 4] = 0x1FC; mCru[(0xA00 + 68 * 4) / 4] = 0x36;
  SceneLinux ();
}

static void SceneAllOn (void) {
  struct state  Before;

  OnBoard ();
  Before = State ();
  ReadyToBoot ();
  Exit (ExitBootServicesOsLinux);
  Check (Same (Before, State ()), "what was on before stays on, with its clocks, ring and rail");
}

static void Untouched (EXIT_BOOT_SERVICES_OS_TYPE Os, const char *What) {
  struct state  On;

  ReadyToBoot ();
  On = State ();
  Exit (Os);
  Check (mWrites == 0 && Same (On, State ()) && (mUp & ON_WITH_OPTIONS) == ON_WITH_OPTIONS, What);
}

static void SceneWindows (void) { Untouched (ExitBootServicesOsWindows, "Windows finds all of it on, no register written"); }
static void SceneUnknown (void) { Untouched (ExitBootServicesOsUnknown, "an unknown OS too"); }
static void SceneNoFdt (void)   { mFdt = NULL; Untouched (ExitBootServicesOsLinux, "Linux without a device tree too"); }
static void SceneAcpi (void)    { gOptMode = 1; Untouched (ExitBootServicesOsLinux, "ACPI mode too"); }

static void SceneOff (void) {
  struct state  Before = State ();

  gOptOn = 0;
  ReadyToBoot ();
  Exit (ExitBootServicesOsLinux);
  Check (mWrites == 0 && Same (Before, State ()), "options off: no register written");
}

static void SceneTimeout (void) {
  struct state  Before = State ();

  mStuckOff = RKVDEC1;
  ReadyToBoot ();
  Check (!(mUp & B (RKVDEC1)), "rkvdec1 did not come up");
  Exit (ExitBootServicesOsLinux);
  Check (Same (Before, State ()), "and nothing is left asking for it");
}

static void SceneStuckBus (void) {
  mRailOn = 0;
  ReadyToBoot ();
  mStuckBus = BIT2;                          /* npu1's */
  Exit (ExitBootServicesOsLinux);
  Check ((mUp & (NPU_ALL | B (NPU))) == (B (NPU) | B (NPUTOP) | B (NPU1)) && mRailOn, "npu1 does not go idle: it, nputop and the rail stay on");
  Check (!(mUp & (B (VDPU) | B (RKVDEC0) | B (RKVDEC1) | B (AV1) | B (VENC0) | B (GPU))), "the rest goes off");
}

int main (void) {
  static const struct { const char *Name; void (*Run)(void); } Scenes[] = {
    { "TaishanPi 4M, Linux", SceneLinux },
    { "GPU on before, Linux", Scene4MGpuOn },
    { "NPU rail off before, Linux", SceneRailOff },
    { "gates closed and resets asserted before, Linux", SceneClosed },
    { "all on before, Linux", SceneAllOn },
    { "Windows", SceneWindows },
    { "unknown OS", SceneUnknown },
    { "Linux, no device tree", SceneNoFdt },
    { "Linux, ACPI mode", SceneAcpi },
    { "options off, Linux", SceneOff },
    { "a domain that does not come up", SceneTimeout },
    { "a bus that does not go idle", SceneStuckBus },
  };
  int  i, Status, Bad = 0;

  mBs.LocateProtocol     = Locate;
  mBs.LocateHandleBuffer = LocateHandles;
  mBs.HandleProtocol     = Handle;
  mBs.FreePool           = Free;
  mBs.Stall              = Stall;
  mScmi.RateGet          = RateGet;
  mScmi.RateSet          = RateSet;

  /* one process each: the driver runs once in a start */
  for (i = 0; i < ARRAY_SIZE (Scenes); i++) {
    printf ("%s\n", Scenes[i].Name);
    fflush (stdout);
    if (fork () == 0) {
      Board ();
      Scenes[i].Run ();
      exit (mFailed != 0);
    }
    wait (&Status);
    Bad += (Status != 0);
  }
  return Bad != 0;
}
