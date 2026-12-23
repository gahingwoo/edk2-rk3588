/** @file
 *
 *  Which PCIe segments have an NVMe drive on their root port.  Read at
 *  ExitBootServices, so from the registers and without any protocol.  A
 *  drive behind a PCIe switch is not found.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include <Uefi.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/Rk3588Pcie.h>

#include "PcieNvme.h"

#define PCIE_CLIENT_LTSSM_STATUS  0x0300
#define  LTSSM_LINK_UP            (BIT16 | BIT17)

#define PCI_CLASS_REVISION  0x08
#define  PCI_CLASS_NVME     0x010802

UINT32
PcieNvmeSegments (
  VOID
  )
{
  UINT32  Mask;
  UINT32  Nvme;
  UINTN   Segment;
  UINTN   Cfg;

  Nvme = 0;
  Mask = PcdGet32 (PcdPcieLinkUpSegmentsMask);
  for (Segment = 0; Segment < NUM_PCIE_CONTROLLER; Segment++) {
    //
    // Registers of a segment that never came up may have no clock, and the
    // device behind a link that has gone down since must not be read.
    //
    if (((Mask & (1U << Segment)) == 0) ||
        ((MmioRead32 (PCIE_APB_BASE (Segment) + PCIE_CLIENT_LTSSM_STATUS) & LTSSM_LINK_UP) != LTSSM_LINK_UP))
    {
      continue;
    }

    Cfg = (UINTN)(PCIE_CFG_BASE (Segment) + PCIE_BUS_BASE_OFFSET (Segment) + SIZE_1MB);
    if ((MmioRead32 (Cfg + PCI_CLASS_REVISION) >> 8) == PCI_CLASS_NVME) {
      Nvme |= 1U << Segment;
    }
  }

  return Nvme;
}
