/** @file
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef PCIE_NVME_H
#define PCIE_NVME_H

/**
  @return  A bit for each segment with an NVMe drive on its root port.
**/
UINT32
PcieNvmeSegments (
  VOID
  );

#endif
