/** @file
*  DWC3 XHCI controller #0 in host mode.
*
*  Copyright (c) 2023, Mario Bălănică <mariobalanica02@gmail.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "AcpiTables.h"

Device (XHC0) {
    Name (_HID, "PNP0D10")
    Name (_UID, Zero)
    Name (_CCA, Zero)

#ifdef BOARD_XHC0_USBC_DP
    //
    // 0 when Windows could not start this controller: 4-lane DisplayPort on
    // the USB-C port turned USB 3 off and the xHC's registers do not agree
    // on its ports.  AcpiPlatformDxe checks that at ExitBootServices and
    // patches XH0P.  Keep it a plain Name.
    //
    Name (XH0P, 1)
    Method (_STA) {
        If (XH0P) {
            Return (0xf)
        }
        Return (0x0)
    }
#endif

    Method (_CRS, 0x0, Serialized) {
        Name (RBUF, ResourceTemplate() {
            Memory32Fixed (ReadWrite, 0xfc000000, 0x400000)
            Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 252 }
        })
        Return (RBUF)
    }   
}
