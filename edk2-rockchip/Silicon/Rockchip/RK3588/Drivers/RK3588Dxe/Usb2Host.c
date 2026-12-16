/** @file
 *
 *  USB 2.0 host (EHCI + OHCI) clocks for the OS.
 *
 *  Linux binds usb_host0/1_ehci and usb_host0/1_ohci with the clocks
 *  hclk_host, hclk_host_arb, aclk_usb and the USB2 PHY's own output clock
 *  (<&u2phy2>, <&u2phy3> in rk3588-base.dtsi) and holds all of them while
 *  the controller is bound. The PHY clock is "clk480m" in
 *  phy-rockchip-inno-usb2.c: preparing it clears clkout_ctl, bit 0 of the
 *  RK3588 USB2PHY_GRF_CON0. On RK3576 the same driver's clkout_ctl is the
 *  bit the TRM calls common_on_n: 0 keeps the PHY's REFCLK logic, bias
 *  and PLL powered while the port is in suspend.
 *
 *  An OS without a clock framework (Windows) has no consumer for these,
 *  and firmware never cleared the PHY bit. Once EHCI suspends an idle
 *  port the PHY may then stop its PLL; the OHCI 48 MHz clock comes from
 *  it, and an OHCI register access without that clock is the likely
 *  cause of the whole-SoC stall seen when Windows' rkohci loads (EHCI
 *  registers keep working, they need hclk only). Not proven on a board.
 *
 *  So: open the CRU gates of both USB 2.0 hosts and clear clkout_ctl on
 *  both host PHYs, when this driver loads and again at ExitBootServices,
 *  as Linux would hold them. Resets are left alone; they are deasserted
 *  out of reset and nothing here asserts them.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include "Usb2Host.h"

#define CRU_BASE_ADDR       0xFD7C0000
#define CRU_GATE_CON42      (CRU_BASE_ADDR + 0x08A8)
#define CRU_GATE_CON43      (CRU_BASE_ADDR + 0x08AC)

//
// CLKGATE_CON42 (clk-rk3588.c, RK3588.h): 0 aclk_usb_root, 1 hclk_usb_root,
// 2 aclk_usb, 3 hclk_usb, 10 hclk_host0, 11 hclk_host_arb0, 12 hclk_host1,
// 13 hclk_host_arb1, 15 utmi_ohci_clk48_host0. CLKGATE_CON43 bit 0:
// utmi_ohci_clk48_host1. A set bit gates the clock.
//
#define CRU_GATE42_USB2_HOSTS  (BIT0 | BIT1 | BIT2 | BIT3 | BIT10 | BIT11 | \
                                BIT12 | BIT13 | BIT15)
#define CRU_GATE43_USB2_HOSTS  BIT0

#define USB2PHY2_GRF_BASE   0xFD5D8000      // u2phy2, usb_host0 (EHC0, OHC0)
#define USB2PHY3_GRF_BASE   0xFD5DC000      // u2phy3, usb_host1 (EHC1, OHC1)
#define USB2PHY_GRF_CON0    0x0000
#define USB2PHY_GRF_CON2    0x0008
#define USB2PHY_CLKOUT_CTL  BIT0            // CON0: 1 = PHY clocks may stop in suspend

STATIC EFI_EVENT  mUsb2HostExitBootServicesEvent;

STATIC
VOID
Usb2HostClocksOn (
  IN CONST CHAR8  *When
  )
{
  UINT32  Gate42;
  UINT32  Gate43;
  UINT32  Phy2Con0;
  UINT32  Phy3Con0;

  Gate42   = MmioRead32 (CRU_GATE_CON42);
  Gate43   = MmioRead32 (CRU_GATE_CON43);
  Phy2Con0 = MmioRead32 (USB2PHY2_GRF_BASE + USB2PHY_GRF_CON0);
  Phy3Con0 = MmioRead32 (USB2PHY3_GRF_BASE + USB2PHY_GRF_CON0);

  //
  // Rockchip write-mask registers: the upper half selects the bits written.
  //
  MmioWrite32 (CRU_GATE_CON42, CRU_GATE42_USB2_HOSTS << 16);
  MmioWrite32 (CRU_GATE_CON43, CRU_GATE43_USB2_HOSTS << 16);
  MmioWrite32 (USB2PHY2_GRF_BASE + USB2PHY_GRF_CON0, USB2PHY_CLKOUT_CTL << 16);
  MmioWrite32 (USB2PHY3_GRF_BASE + USB2PHY_GRF_CON0, USB2PHY_CLKOUT_CTL << 16);

  DEBUG ((
    DEBUG_INFO,
    "Usb2Host (%a): CRU gate42 0x%04x -> 0x%04x, gate43 0x%04x -> 0x%04x, "
    "u2phy2 con0 0x%04x -> 0x%04x con2 0x%04x, u2phy3 con0 0x%04x -> 0x%04x con2 0x%04x\n",
    When,
    Gate42 & 0xFFFF,
    MmioRead32 (CRU_GATE_CON42) & 0xFFFF,
    Gate43 & 0xFFFF,
    MmioRead32 (CRU_GATE_CON43) & 0xFFFF,
    Phy2Con0 & 0xFFFF,
    MmioRead32 (USB2PHY2_GRF_BASE + USB2PHY_GRF_CON0) & 0xFFFF,
    MmioRead32 (USB2PHY2_GRF_BASE + USB2PHY_GRF_CON2) & 0xFFFF,
    Phy3Con0 & 0xFFFF,
    MmioRead32 (USB2PHY3_GRF_BASE + USB2PHY_GRF_CON0) & 0xFFFF,
    MmioRead32 (USB2PHY3_GRF_BASE + USB2PHY_GRF_CON2) & 0xFFFF
    ));
}

STATIC
VOID
EFIAPI
Usb2HostOnExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  //
  // No DEBUG here: the console may already be gone. The values are the
  // ones logged at load unless something in between changed them.
  //
  MmioWrite32 (CRU_GATE_CON42, CRU_GATE42_USB2_HOSTS << 16);
  MmioWrite32 (CRU_GATE_CON43, CRU_GATE43_USB2_HOSTS << 16);
  MmioWrite32 (USB2PHY2_GRF_BASE + USB2PHY_GRF_CON0, USB2PHY_CLKOUT_CTL << 16);
  MmioWrite32 (USB2PHY3_GRF_BASE + USB2PHY_GRF_CON0, USB2PHY_CLKOUT_CTL << 16);
}

VOID
EFIAPI
Usb2HostInit (
  VOID
  )
{
  EFI_STATUS  Status;

  Usb2HostClocksOn ("load");

  Status = gBS->CreateEvent (
                  EVT_SIGNAL_EXIT_BOOT_SERVICES,
                  TPL_NOTIFY,
                  Usb2HostOnExitBootServices,
                  NULL,
                  &mUsb2HostExitBootServicesEvent
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Usb2Host: no ExitBootServices event: %r\n", Status));
  }
}
