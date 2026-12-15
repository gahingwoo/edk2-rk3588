/** @file
 *
 *  No USB-C port managed by the firmware (UsbcPortLib.h).
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/UsbcPortLib.h>

CONST USBC_PORT *
EFIAPI
UsbcPortGet (
  IN UINT32  UsbDpPhyId
  )
{
  return NULL;
}
