/** @file
 *
 *  What the PCIe controllers and the devices on them look like when an ACPI
 *  OS takes over (a log for each link that is up), and the two test switches
 *  for the PCIe 3.0 slot that act at that point:
 *
 *    PcdPcie30NvmeStop  disable an NVMe controller (CC.EN = 0) and its DMA
 *    PcdPcie30Intx      0: mask the legacy interrupts of the slot
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/Rk3588Pcie.h>
#include <Library/UefiBootServicesTableLib.h>

#include "PcieHandoff.h"

#define PCIE_CLIENT_INTR_STATUS_LEGACY  0x0008
#define PCIE_CLIENT_INTR_MASK_LEGACY    0x001C
#define PCIE_CLIENT_POWER_CON           0x002C
#define PCIE_CLIENT_LTSSM_STATUS        0x0300
#define  LTSSM_LINK_UP                  (BIT16 | BIT17)

#define PCI_COMMAND_STATUS   0x04
#define  PCI_COMMAND_MASTER  BIT2
#define PCI_CLASS_REVISION   0x08
#define  PCI_CLASS_NVME      0x010802
#define PCI_BAR0             0x10
#define PCI_BUS_NUMBERS      0x18
#define PCI_CAP_POINTER      0x34

#define PCI_CAP_ID_PCIE       0x10
#define PCIE_EXT_CAP_ID_AER   0x0001
#define PCIE_EXT_CAP_ID_L1SS  0x001E

#define NVME_REG_INTMS   0x0C
#define NVME_REG_CC      0x14
#define  NVME_CC_EN      BIT0
#define NVME_REG_CSTS    0x1C
#define  NVME_CSTS_RDY   BIT0

STATIC
UINT32
FindCap (
  IN UINTN  Cfg,
  IN UINT8  Id
  )
{
  UINT32  Offset;
  UINT32  Header;
  UINTN   Count;

  Offset = MmioRead32 (Cfg + PCI_CAP_POINTER) & 0xFC;
  for (Count = 0; (Offset >= 0x40) && (Count < 48); Count++) {
    Header = MmioRead32 (Cfg + Offset);
    if ((Header & 0xFF) == Id) {
      return Offset;
    }

    Offset = (Header >> 8) & 0xFC;
  }

  return 0;
}

STATIC
UINT32
FindExtCap (
  IN UINTN   Cfg,
  IN UINT16  Id
  )
{
  UINT32  Offset;
  UINT32  Header;
  UINTN   Count;

  Offset = 0x100;
  for (Count = 0; (Offset >= 0x100) && (Count < 48); Count++) {
    Header = MmioRead32 (Cfg + Offset);
    if ((Header == 0) || (Header == MAX_UINT32)) {
      break;
    }

    if ((Header & 0xFFFF) == Id) {
      return Offset;
    }

    Offset = (Header >> 20) & 0xFFC;
  }

  return 0;
}

STATIC
VOID
DumpFunction (
  IN CONST CHAR8  *Name,
  IN UINTN        Cfg
  )
{
  UINT32  Cap;

  DEBUG ((
    DEBUG_ERROR,
    "PCIe handoff:   %a: ID %08x class %08x command/status %08x BAR0 %08x %08x reg18 %08x\n",
    Name,
    MmioRead32 (Cfg),
    MmioRead32 (Cfg + PCI_CLASS_REVISION),
    MmioRead32 (Cfg + PCI_COMMAND_STATUS),
    MmioRead32 (Cfg + PCI_BAR0),
    MmioRead32 (Cfg + PCI_BAR0 + 4),
    MmioRead32 (Cfg + PCI_BUS_NUMBERS)
    ));

  Cap = FindCap (Cfg, PCI_CAP_ID_PCIE);
  if (Cap != 0) {
    DEBUG ((
      DEBUG_ERROR,
      "PCIe handoff:   %a: DEVCAP %08x DEVCTL/STA %08x LNKCAP %08x LNKCTL/STA %08x\n",
      Name,
      MmioRead32 (Cfg + Cap + 0x4),
      MmioRead32 (Cfg + Cap + 0x8),
      MmioRead32 (Cfg + Cap + 0xC),
      MmioRead32 (Cfg + Cap + 0x10)
      ));
  }

  Cap = FindExtCap (Cfg, PCIE_EXT_CAP_ID_L1SS);
  if (Cap != 0) {
    DEBUG ((
      DEBUG_ERROR,
      "PCIe handoff:   %a: L1SS CAP %08x CTL1 %08x\n",
      Name,
      MmioRead32 (Cfg + Cap + 0x4),
      MmioRead32 (Cfg + Cap + 0x8)
      ));
  }

  Cap = FindExtCap (Cfg, PCIE_EXT_CAP_ID_AER);
  if (Cap != 0) {
    DEBUG ((
      DEBUG_ERROR,
      "PCIe handoff:   %a: AER uncorrectable %08x correctable %08x\n",
      Name,
      MmioRead32 (Cfg + Cap + 0x4),
      MmioRead32 (Cfg + Cap + 0x10)
      ));
  }
}

/**
  The CPU address of a memory BAR 0, or 0 if it is not in this segment's
  windows.
**/
STATIC
UINTN
Bar0Address (
  IN UINTN  Segment,
  IN UINTN  Cfg
  )
{
  UINT32  Low;
  UINT64  Bus;

  Low = MmioRead32 (Cfg + PCI_BAR0);
  if ((Low & BIT0) != 0) {
    return 0;
  }

  Bus = Low & ~0xFU;
  if ((Low & (BIT1 | BIT2)) == BIT2) {
    Bus |= LShiftU64 (MmioRead32 (Cfg + PCI_BAR0 + 4), 32);
  }

  if ((Bus >= PCIE_MEM32_BUS_BASE) && (Bus < (UINT64)PCIE_MEM32_BUS_BASE + PCIE_MEM32_SIZE)) {
    return (UINTN)(Bus + PCIE_MEM32_TRANSLATION (Segment));
  }

  if ((Bus >= PCIE_MEM64_BASE (Segment)) && (Bus < PCIE_MEM64_BASE (Segment) + PCIE_MEM64_SIZE)) {
    return (UINTN)Bus;
  }

  return 0;
}

STATIC
VOID
HandoffNvme (
  IN UINTN  Segment,
  IN UINTN  Cfg
  )
{
  UINTN  Bar;
  UINTN  Retry;

  Bar = Bar0Address (Segment, Cfg);
  if ((Bar == 0) || ((MmioRead32 (Cfg + PCI_COMMAND_STATUS) & BIT1) == 0)) {
    DEBUG ((DEBUG_ERROR, "PCIe handoff:   NVMe: registers not mapped\n"));
    return;
  }

  DEBUG ((
    DEBUG_ERROR,
    "PCIe handoff:   NVMe at 0x%lx: CC %08x CSTS %08x INTMS %08x\n",
    (UINT64)Bar,
    MmioRead32 (Bar + NVME_REG_CC),
    MmioRead32 (Bar + NVME_REG_CSTS),
    MmioRead32 (Bar + NVME_REG_INTMS)
    ));

  if ((Segment > PCIE_SEGMENT_PCIE30X2) || (PcdGet8 (PcdPcie30NvmeStop) == 0)) {
    return;
  }

  MmioAnd32 (Bar + NVME_REG_CC, ~(UINT32)NVME_CC_EN);
  for (Retry = 0; Retry < 5000; Retry++) {
    if ((MmioRead32 (Bar + NVME_REG_CSTS) & NVME_CSTS_RDY) == 0) {
      break;
    }

    gBS->Stall (1000);
  }

  //
  // The upper half of the register is the status, cleared by writing ones.
  //
  MmioWrite16 (Cfg + PCI_COMMAND_STATUS, (UINT16)(MmioRead16 (Cfg + PCI_COMMAND_STATUS) & ~PCI_COMMAND_MASTER));

  DEBUG ((
    DEBUG_ERROR,
    "PCIe handoff:   NVMe stopped (setup) after %u ms, CSTS %08x\n",
    (UINT32)Retry,
    MmioRead32 (Bar + NVME_REG_CSTS)
    ));
}

UINT32
PcieHandoff (
  VOID
  )
{
  UINT32  Mask;
  UINT32  Nvme;
  UINTN   Segment;
  UINTN   Apb;
  UINTN   Cfg;

  Nvme = 0;
  Mask = PcdGet32 (PcdPcieLinkUpSegmentsMask);
  for (Segment = 0; Segment < NUM_PCIE_CONTROLLER; Segment++) {
    if ((Mask & (1U << Segment)) == 0) {
      continue;
    }

    Apb = PCIE_APB_BASE (Segment);
    DEBUG ((
      DEBUG_ERROR,
      "PCIe handoff: segment %u: LTSSM %08x legacy interrupt status %08x mask %08x power %08x\n",
      (UINT32)Segment,
      MmioRead32 (Apb + PCIE_CLIENT_LTSSM_STATUS),
      MmioRead32 (Apb + PCIE_CLIENT_INTR_STATUS_LEGACY),
      MmioRead32 (Apb + PCIE_CLIENT_INTR_MASK_LEGACY),
      MmioRead32 (Apb + PCIE_CLIENT_POWER_CON)
      ));

    DumpFunction ("root port", (UINTN)PCIE_DBI_BASE (Segment));

    //
    // Never touch the device behind a link that has gone down since.
    //
    if ((MmioRead32 (Apb + PCIE_CLIENT_LTSSM_STATUS) & LTSSM_LINK_UP) == LTSSM_LINK_UP) {
      Cfg = (UINTN)(PCIE_CFG_BASE (Segment) + PCIE_BUS_BASE_OFFSET (Segment) + SIZE_1MB);
      DumpFunction ("device", Cfg);
      if ((MmioRead32 (Cfg + PCI_CLASS_REVISION) >> 8) == PCI_CLASS_NVME) {
        Nvme |= 1U << Segment;
        HandoffNvme (Segment, Cfg);
      }
    } else {
      DEBUG ((DEBUG_ERROR, "PCIe handoff:   link is down now\n"));
    }

    if ((Segment <= PCIE_SEGMENT_PCIE30X2) && (PcdGet8 (PcdPcie30Intx) == 0)) {
      MmioWrite32 (Apb + PCIE_CLIENT_INTR_MASK_LEGACY, 0x000F000F);
      DEBUG ((
        DEBUG_ERROR,
        "PCIe handoff:   legacy interrupts masked (setup), mask now %08x\n",
        MmioRead32 (Apb + PCIE_CLIENT_INTR_MASK_LEGACY)
        ));
    }
  }

  return Nvme;
}
