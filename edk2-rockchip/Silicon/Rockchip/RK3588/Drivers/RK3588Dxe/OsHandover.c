/** @file
 *
 *  Give Linux with a device tree the GPU, the NPU, the video decoder and the
 *  encoder as they were before Gpu.c, Npu.c, Vdec.c and Venc.c.
 *
 *  Those four switch the blocks on at the first ReadyToBoot for an OS with
 *  ACPI, which has no driver for clocks, supplies and power domains.  With
 *  "Config Table Mode" = Both the OS may be Linux, which takes the device
 *  tree and does have them, and some kernels cannot cope with these blocks
 *  being on.  Mainline's pm-domains.c switches a domain that needs a
 *  regulator off while it adds it: on the RK3588 PD_GPU and PD_NPU, and
 *  PD_VCODEC since "pmdomain: rockchip: Fix PD_VCODEC for RK3588".  Until
 *  "pmdomain: rockchip: switch off the subdomains of a regulator domain at
 *  probe" it did that before it looked at the domains below.  NPUTOP, NPU1,
 *  NPU2, RKVDEC0, RKVDEC1 and VENC0, left on by us, then lost their parent
 *  without an idle request to their bus.  If they still read as on,
 *  pm_genpd_add_subdomain() refuses an on domain below an off one, and the
 *  power controller, which the display needs as well, does not probe.
 *
 *  Which OS starts is known at ExitBootServices and not before: Windows can
 *  follow a first ReadyToBoot that led nowhere, or be started by GRUB.  So
 *  the blocks are switched on as ever, and switched off again here when it
 *  is Linux and there is a device tree.  For Windows, for an OS that is not
 *  recognized and for Linux with ACPI alone nothing is written.
 *
 *  Linux with acpi=force in Both mode gets the blocks off as well: the
 *  firmware cannot see that option.  It has no driver for our ACPI devices,
 *  whose _STA reads the PMU and the CRU and says absent (AcpiPlatformDxe
 *  does it for the GPU).
 *
 *  An SDIO Wi-Fi module that SdioWifi.c switched on goes back too: that file
 *  notes and undoes its own registers, SdioWifiRestore ().
 *
 *  Two things stay.  TF-A keeps the 300 MHz that Gpu.c asked it for: Linux
 *  sets the GPU's rate through TF-A as well, before it uses the GPU.  And the
 *  thermal shutdown stays armed until Linux's driver resets the TSADC.
 *
 *  The hook runs before the real ExitBootServices, so boot services and the
 *  I2C bus of vdd_npu_s0 still work.  The I2C stack allocates from the pool,
 *  which can make the caller's memory map key stale.  The caller is always
 *  Linux's EFI stub here, and efi_exit_boot_services() then reads the map
 *  again and repeats the call, as the UEFI specification asks for.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Guid/Fdt.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/ExitBootServicesOsNotify.h>
#include <Soc.h>
#include <VarStoreData.h>

#include "Npu.h"
#include "OsHandover.h"
#include "SdioWifi.h"

/* rk3588_pmu in pm-domains.c, PMU at 0xfd8d8000. */
#define PMU_REQ            (SYS_PMU_BASE + 0x10C)
#define PMU_ACK            (SYS_PMU_BASE + 0x118)
#define PMU_IDLE           (SYS_PMU_BASE + 0x120)
#define PMU_PWR            (SYS_PMU_BASE + 0x14C)
#define PMU_PWR_STATUS     (SYS_PMU_BASE + 0x180)
#define PMU_MEM_PWR        (SYS_PMU_BASE + 0x1A0)
#define PMU_MEM_STATUS     (SYS_PMU_BASE + 0x1F8)
#define PMU_REPAIR_STATUS  (SYS_PMU_BASE + 0x290)

#define CRU_CLKSEL(n)   (CRU_BASE + 0x300 + (n) * 4)
#define CRU_GATE(n)     (CRU_BASE + 0x800 + (n) * 4)
#define CRU_SOFTRST(n)  (CRU_BASE + 0xA00 + (n) * 4)

#define POLL_TIMEOUT_US  10000

/* PMU_REPAIR_STATUS */
#define ON_GPU      BIT1
#define ON_NPUTOP   BIT2
#define ON_NPU1     BIT3
#define ON_NPU2     BIT4
#define ON_VENC0    BIT5
#define ON_VENC1    BIT6
#define ON_RKVDEC0  BIT7
#define ON_RKVDEC1  BIT8
#define ON_VDPU     BIT9
#define ON_RGA30    BIT10
#define ON_AV1      BIT11

typedef struct {
  CONST CHAR8    *Name;
  UINT32         PwrBit;      /* PWR, and PWR_STATUS (1 = off) without RepairBit */
  UINT32         RepairBit;   /* REPAIR_STATUS: 1 = on */
  UINT32         IdleBit;     /* REQ / ACK / IDLE; 0: no bus of its own */
  UINT32         Below;       /* REPAIR_STATUS of the domains below it */
} HANDOVER_DOMAIN;

/* rk3588_pm_domains[] and the tree in rk3588-base.dtsi, leaves first. */
STATIC CONST HANDOVER_DOMAIN  mDomains[] = {
  { "venc0",   BIT6,  ON_VENC0,   BIT4, ON_VENC1                                     },
  { "rkvdec0", BIT8,  ON_RKVDEC0, BIT6, 0                                            },
  { "rkvdec1", BIT9,  ON_RKVDEC1, BIT7, 0                                            },
  { "av1",     BIT12, ON_AV1,     BIT9, 0                                            },
  { "vdpu",    BIT10, ON_VDPU,    BIT8, ON_RKVDEC0 | ON_RKVDEC1 | ON_AV1 | ON_RGA30  },
  { "vcodec",  BIT2,  0,          0,    ON_RKVDEC0 | ON_RKVDEC1 | ON_VENC0 | ON_VENC1 },
  { "npu1",    BIT4,  ON_NPU1,    BIT2, 0                                            },
  { "npu2",    BIT5,  ON_NPU2,    BIT3, 0                                            },
  { "nputop",  BIT3,  ON_NPUTOP,  BIT1, ON_NPU1 | ON_NPU2                            },
  { "npu",     BIT1,  0,          0,    ON_NPUTOP | ON_NPU1 | ON_NPU2                },
  { "gpu",     BIT0,  ON_GPU,     BIT0, 0                                            },
};

typedef struct {
  UINT32    Address;
  UINT32    Mask;             /* the bits the four files write */
} HANDOVER_REGISTER;

/* All with a write mask in the high half.  In the order they are put back:
 * the resets while the clocks run, and the rates once the gates are as they
 * were. */
STATIC CONST HANDOVER_REGISTER  mRegisters[] = {
  { PMU_MEM_PWR,       0x1F78 },
  { CRU_SOFTRST (27),  0x000F },
  { CRU_SOFTRST (28),  0x000F },
  { CRU_SOFTRST (29),  0x2028 },
  { CRU_SOFTRST (30),  0x03C1 },
  { CRU_SOFTRST (40),  0x03FC },
  { CRU_SOFTRST (41),  0x01FC },
  { CRU_SOFTRST (47),  0x007C },
  { CRU_SOFTRST (68),  0x0036 },
  { CRU_GATE (27),     0x0005 },
  { CRU_GATE (28),     0x0005 },
  { CRU_GATE (29),     0x2013 },
  { CRU_GATE (30),     0x0143 },
  { CRU_GATE (40),     0x03FF },
  { CRU_GATE (41),     0x01FF },
  { CRU_GATE (44),     0x0027 },
  { CRU_GATE (47),     0x007F },
  { CRU_GATE (66),     0x00D2 },
  { CRU_GATE (68),     0x003F },
  { CRU_CLKSEL (73),   0x03FC },
  { CRU_CLKSEL (74),   0x0011 },
  { CRU_CLKSEL (89),   0x01FC },
  { CRU_CLKSEL (90),   0x1FFF },
  { CRU_CLKSEL (91),   0x003F },
  { CRU_CLKSEL (93),   0x7FFC },
  { CRU_CLKSEL (94),   0x1FFF },
  { CRU_CLKSEL (102),  0xFFFF },
  { CRU_CLKSEL (163),  0x01FF },
};

typedef struct {
  CONST CHAR8    *Name;
  UINT32         Address;
} HANDOVER_STATUS;

STATIC CONST HANDOVER_STATUS  mStatus[] = {
  { "PWR_STATUS",    PMU_PWR_STATUS    },
  { "REPAIR_STATUS", PMU_REPAIR_STATUS },
  { "REQ",           PMU_REQ           },
  { "IDLE",          PMU_IDLE          },
  { "MEM_STATUS",    PMU_MEM_STATUS    },
};

STATIC BOOLEAN  mRecorded;
STATIC UINT32   mRegistersBefore[ARRAY_SIZE (mRegisters)];
STATIC UINT32   mStatusBefore[ARRAY_SIZE (mStatus)];
STATIC UINT32   mPwrBefore;
STATIC BOOLEAN  mOnBefore[ARRAY_SIZE (mDomains)];
STATIC BOOLEAN  mIdleBefore[ARRAY_SIZE (mDomains)];

STATIC
BOOLEAN
PollBits (
  IN UINTN   Address,
  IN UINT32  Mask,
  IN UINT32  Want
  )
{
  UINTN  Elapsed;

  for (Elapsed = 0; Elapsed < POLL_TIMEOUT_US; Elapsed++) {
    if ((MmioRead32 (Address) & Mask) == Want) {
      return TRUE;
    }

    MicroSecondDelay (1);
  }

  return FALSE;
}

/* rockchip_pmu_domain_is_on(). */
STATIC
BOOLEAN
DomainIsOn (
  IN CONST HANDOVER_DOMAIN  *Pd
  )
{
  if (Pd->RepairBit != 0) {
    return (MmioRead32 (PMU_REPAIR_STATUS) & Pd->RepairBit) != 0;
  }

  return (MmioRead32 (PMU_PWR_STATUS) & Pd->PwrBit) == 0;
}

/* rockchip_pmu_set_idle_request(true); on failure the request is taken back. */
STATIC
BOOLEAN
DomainIdle (
  IN CONST HANDOVER_DOMAIN  *Pd
  )
{
  if (Pd->IdleBit == 0) {
    return TRUE;
  }

  MmioWrite32 (PMU_REQ, (Pd->IdleBit << 16) | Pd->IdleBit);
  if (PollBits (PMU_ACK, Pd->IdleBit, Pd->IdleBit) && PollBits (PMU_IDLE, Pd->IdleBit, Pd->IdleBit)) {
    return TRUE;
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: handover: %a bus did not go idle (ACK=0x%08x IDLE=0x%08x)\n",
    Pd->Name,
    MmioRead32 (PMU_ACK),
    MmioRead32 (PMU_IDLE)
    ));
  MmioWrite32 (PMU_REQ, Pd->IdleBit << 16);
  return FALSE;
}

/*
 * One domain back to what it was, in rockchip_pd_power(false)'s order.  A
 * domain is never cut with one below it still on.
 */
STATIC
VOID
DomainRestore (
  IN UINTN  Index
  )
{
  CONST HANDOVER_DOMAIN  *Pd;

  Pd = &mDomains[Index];

  if (mOnBefore[Index]) {
    if (mIdleBefore[Index] && ((MmioRead32 (PMU_IDLE) & Pd->IdleBit) == 0)) {
      DomainIdle (Pd);
    }

    return;
  }

  if (!DomainIsOn (Pd)) {
    /* A power-on that timed out: take the request back. */
    if ((mPwrBefore & ~MmioRead32 (PMU_PWR) & Pd->PwrBit) != 0) {
      MmioWrite32 (PMU_PWR, (Pd->PwrBit << 16) | Pd->PwrBit);
    }

    return;
  }

  if ((MmioRead32 (PMU_REPAIR_STATUS) & Pd->Below) != 0) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: handover: %a stays on, a domain below it is on\n", Pd->Name));
    return;
  }

  if (!DomainIdle (Pd)) {
    return;
  }

  MmioWrite32 (PMU_PWR, (Pd->PwrBit << 16) | Pd->PwrBit);
  if (Pd->RepairBit != 0) {
    PollBits (PMU_REPAIR_STATUS, Pd->RepairBit, 0);
  } else {
    PollBits (PMU_PWR_STATUS, Pd->PwrBit, Pd->PwrBit);
  }

  if (DomainIsOn (Pd)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: handover: %a did not switch off\n", Pd->Name));
  }
}

STATIC
VOID
OsHandoverUndo (
  VOID
  )
{
  UINTN   Index;
  UINT32  Now;
  UINT32  Changed;
  UINTN   Different;

  SdioWifiRestore ();

  /* While the domains and their clocks are on. */
  NpuRestoreRail (FALSE);
  NpuRestoreRing ();

  for (Index = 0; Index < ARRAY_SIZE (mDomains); Index++) {
    DomainRestore (Index);
  }

  for (Index = 0; Index < ARRAY_SIZE (mRegisters); Index++) {
    Changed = (MmioRead32 (mRegisters[Index].Address) ^ mRegistersBefore[Index]) & mRegisters[Index].Mask;
    if (Changed != 0) {
      MmioWrite32 (mRegisters[Index].Address, (Changed << 16) | (mRegistersBefore[Index] & Changed));
    }
  }

  /* The rail last, as rockchip_pd_power_off() does. */
  NpuRestoreRail (TRUE);

  Different = 0;
  for (Index = 0; Index < ARRAY_SIZE (mRegisters); Index++) {
    Now = MmioRead32 (mRegisters[Index].Address);
    if (((Now ^ mRegistersBefore[Index]) & mRegisters[Index].Mask) != 0) {
      Different++;
      DEBUG ((
        DEBUG_ERROR,
        "RK3588Dxe: handover: 0x%08x is 0x%08x, was 0x%08x\n",
        mRegisters[Index].Address,
        Now,
        mRegistersBefore[Index]
        ));
    }
  }

  for (Index = 0; Index < ARRAY_SIZE (mStatus); Index++) {
    Now = MmioRead32 (mStatus[Index].Address);
    if (Now != mStatusBefore[Index]) {
      Different++;
    }

    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: handover: %a 0x%08x, was 0x%08x\n",
      mStatus[Index].Name,
      Now,
      mStatusBefore[Index]
      ));
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: handover: Linux with a device tree, GPU, NPU and video put back, %u registers differ\n",
    (UINT32)Different
    ));
}

STATIC
VOID
EFIAPI
OsHandoverExitBootServices (
  IN EXIT_BOOT_SERVICES_OS_CONTEXT  *Context
  )
{
  VOID  *Fdt;

  if (!mRecorded || (Context->OsType != ExitBootServicesOsLinux)) {
    return;
  }

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gFdtTableGuid, &Fdt)) || (Fdt == NULL)) {
    return;
  }

  mRecorded = FALSE;
  OsHandoverUndo ();
}

/**
  Note the state before GpuPowerOn (), NpuPowerOn (), VdecPowerOn () and
  VencPowerOn ().  Reads only, the PMU and the CRU, which are always on.
**/
VOID
EFIAPI
OsHandoverRecord (
  VOID
  )
{
  UINTN  Index;

  /* Without ACPI none of them does anything; without a device tree Linux
   * needs what they do. */
  if ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_ACPI_FDT) != CONFIG_TABLE_MODE_ACPI_FDT) {
    return;
  }

  mPwrBefore = MmioRead32 (PMU_PWR);
  for (Index = 0; Index < ARRAY_SIZE (mDomains); Index++) {
    mOnBefore[Index]   = DomainIsOn (&mDomains[Index]);
    mIdleBefore[Index] = (MmioRead32 (PMU_IDLE) & mDomains[Index].IdleBit) != 0;
  }

  for (Index = 0; Index < ARRAY_SIZE (mRegisters); Index++) {
    mRegistersBefore[Index] = MmioRead32 (mRegisters[Index].Address);
  }

  for (Index = 0; Index < ARRAY_SIZE (mStatus); Index++) {
    mStatusBefore[Index] = MmioRead32 (mStatus[Index].Address);
  }

  mRecorded = TRUE;
}

VOID
EFIAPI
OsHandoverRegister (
  VOID
  )
{
  EFI_STATUS                             Status;
  EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL  *Notify;

  if (!mRecorded) {
    return;
  }

  Status = gBS->LocateProtocol (&gExitBootServicesOsNotifyProtocolGuid, NULL, (VOID **)&Notify);
  if (!EFI_ERROR (Status)) {
    Status = Notify->RegisterHandler (Notify, OsHandoverExitBootServices);
  }

  ASSERT_EFI_ERROR (Status);
}
