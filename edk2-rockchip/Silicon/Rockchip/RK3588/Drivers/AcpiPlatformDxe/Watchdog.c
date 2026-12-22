/** @file
 *
 *  The hardware watchdog (WDT_NS) for an ACPI OS: prepares the block and
 *  fills in the WDAT (AcpiTables/Wdat.aslc) before it is installed.
 *  Ported from edk2-rk3576.
 *
 *  Only with "Hardware watchdog" on in setup (PcdHwWatchdog, default off),
 *  on a board that sets PcdHwWatchdogSupported.  Otherwise the table is not
 *  installed and nothing here touches the hardware.
 *
 *  The block gets its clocks opened and a pulse on its two resets, so it
 *  starts stopped whatever ran before.  That its expiry resets the chip is
 *  set by TF-A (rk3588 soc.c system_reset_init: CRU_GLB_RST_CON and the
 *  secure BUSSGRF_SOC_CON2), which this firmware is built with; with
 *  Rockchip's own BL31 (build.sh --open-tfa false) it is not known.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <IndustryStandard/Acpi.h>
#include <IndustryStandard/WatchdogActionTable.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <RK3588Wdat.h>

#include "Watchdog.h"

STATIC volatile UINT32  *mWdatScratch;

/*
  Get the WDT_NS ready.
*/
STATIC
VOID
WatchdogPrepareHardware (
  VOID
  )
{
  //
  // Clocks open, then the block through its reset: EN = 0, TORR = 0.
  //
  MmioWrite32 (RK3588_CRU_GATE_CON15, RK3588_WDT0_CLK_BITS << 16);
  MmioWrite32 (RK3588_CRU_SOFTRST_CON15, RK3588_WDT0_SRST_ASSERT);
  MmioWrite32 (RK3588_CRU_SOFTRST_CON15, RK3588_WDT0_SRST_ASSERT);
  MmioWrite32 (RK3588_CRU_SOFTRST_CON15, RK3588_WDT0_SRST_DEASSERT);

  DEBUG ((
    DEBUG_ERROR,
    "AcpiPlatform: watchdog: WDT_NS ready, CR 0x%x; GLB_RST_ST 0x%08x, GLB_RST_CON 0x%04x (TF-A sets 0xffdf)\n",
    MmioRead32 (RK3588_WDT_NS_BASE + RK3588_WDT_CR),
    MmioRead32 (RK3588_CRU_GLB_RST_ST),
    MmioRead32 (RK3588_CRU_GLB_RST_CON) & 0xFFFF
    ));
}

BOOLEAN
WatchdogPrepareWdat (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *AcpiHeader
  )
{
  EFI_ACPI_WATCHDOG_ACTION_1_0_TABLE                              *Wdat;
  EFI_ACPI_WATCHDOG_ACTION_1_0_WATCHDOG_ACTION_INSTRUCTION_ENTRY  *Entry;
  EFI_PHYSICAL_ADDRESS                                            Page;
  EFI_STATUS                                                      Status;
  UINT32                                                          Index;
  UINT32                                                          Patched;

  Wdat = (EFI_ACPI_WATCHDOG_ACTION_1_0_TABLE *)AcpiHeader;
  if ((AcpiHeader->Length < sizeof (*Wdat)) ||
      (AcpiHeader->Length < sizeof (*Wdat) + Wdat->NumberWatchdogInstructionEntries * sizeof (*Entry)))
  {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: watchdog: WDAT malformed, not installed\n"));
    return FALSE;
  }

  if (mWdatScratch == NULL) {
    //
    // ACPI NVS: kept out of the OS's RAM and reported to it as firmware's,
    // so the OS can map it the way it maps the WDT registers.
    //
    Status = gBS->AllocatePages (AllocateAnyPages, EfiACPIMemoryNVS, 1, &Page);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "AcpiPlatform: watchdog: no page for the WDAT (%r), not installed\n", Status));
      return FALSE;
    }

    mWdatScratch = (volatile UINT32 *)(UINTN)Page;
    ZeroMem ((VOID *)mWdatScratch, EFI_PAGE_SIZE);
  }

  WatchdogPrepareHardware ();

  mWdatScratch[RK3588_WDAT_SCRATCH_STATUS / 4]    = 0;
  mWdatScratch[RK3588_WDAT_SCRATCH_COUNTDOWN / 4] = RK3588_WDAT_MAX_COUNT;
  mWdatScratch[RK3588_WDAT_SCRATCH_REBOOT / 4]    = 1;

  Entry   = (EFI_ACPI_WATCHDOG_ACTION_1_0_WATCHDOG_ACTION_INSTRUCTION_ENTRY *)(Wdat + 1);
  Patched = 0;
  for (Index = 0; Index < Wdat->NumberWatchdogInstructionEntries; Index++) {
    if ((Entry[Index].RegisterRegion.Address & RK3588_WDAT_SCRATCH_TAG_MASK) == RK3588_WDAT_SCRATCH_TAG) {
      Entry[Index].RegisterRegion.Address = (UINTN)mWdatScratch +
                                            (Entry[Index].RegisterRegion.Address & ~RK3588_WDAT_SCRATCH_TAG_MASK);
      Patched++;
    }
  }

  DEBUG ((
    DEBUG_ERROR,
    "AcpiPlatform: hardware watchdog on, installing the WDAT (%u actions, scratch at 0x%lx, %u entries patched)\n",
    Wdat->NumberWatchdogInstructionEntries,
    (UINT64)(UINTN)mWdatScratch,
    Patched
    ));

  return TRUE;
}
