/** @file
 *
 *  Secondary System Description Table (SSDT): the RK3588's SDIO host
 *  controller with a Wi-Fi module on it, for Windows (woa-rockchip
 *  drivers/sd/dwcmshc and drivers/net/bcmwlsdio).
 *
 *  Installed only when "SDIO Wi-Fi (experimental)" is enabled in setup
 *  (PcdAcpiSdioWifi, off by default) on a board that sets
 *  PcdAcpiSdioWifiSupported: AcpiPlatformDxe skips any SSDT with OEM table
 *  ID "RKSDIO" otherwise.  RK3588Dxe sets the pins and clocks and powers the
 *  module under the same condition (SdioWifi.c); nothing here changes any of
 *  that.
 *
 *  From mainline rk3588-base.dtsi (sdio: mmc@fe2d0000,
 *  "rockchip,rk3588-dw-mshc", 16 KiB, GIC_SPI 204 = GSIV 236, level high,
 *  fifo-depth 0x100) and rk3588s-orangepi-5-pro.dts (&sdio: bus-width 4,
 *  cap-sd-highspeed, cap-sdio-irq, non-removable, no-sd, no-mmc).
 *
 *  The HID is RKCPFE2D, as edk2-rk3576 has it for its SDIO host, and not the
 *  SD slot's RKCPFE2C (Sdhc.asl): the slot's driver, worproject's dwcmshc,
 *  binds only the latter, and woa-rockchip's refuses the slot.
 *
 *  Kept as on the RK3576: 50 MHz (high speed; SDR104 needs tuning, not tried)
 *  and no-1-8-v, which here only says that no voltage switch is wanted.
 *
 *  _STA reports the device only while PD_SDIO is on (PMU_REPAIR_STATUS bit
 *  24) with its bus not idle (PMU_IDLE bit 19) and the controller's clocks
 *  are ungated (CLKGATE_CON75 bits 0-3).  A register access to a powered
 *  down domain is an SError; this keeps a driver from being started against
 *  one.
 *
 *  The module's wake line (GPIO0 PA0) is not declared: the driver takes the
 *  card's interrupt from DAT1.
 *
 *  NOT RUN ON A BOARD.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("SdioWifi.aml", "SSDT", 2, "RKCP  ", "RKSDIO  ", 1)
{
  Scope (\_SB) {
    Device (SDIO) {
      Name (_HID, "RKCPFE2D")
      Name (_UID, 1)
      Name (_CCA, 0)
      Name (_S1D, 1)
      Name (_S2D, 1)
      Name (_S3D, 1)
      Name (_S4D, 1)

      // PMU_IDLE (0xFD8D8000 + 0x120).  Read only.
      OperationRegion (PMUI, SystemMemory, 0xFD8D8120, 0x4)
      Field (PMUI, DWordAcc, NoLock, Preserve) {
        PIDL, 32
      }
      // PMU_REPAIR_STATUS.  Read only.
      OperationRegion (PMUR, SystemMemory, 0xFD8D8290, 0x4)
      Field (PMUR, DWordAcc, NoLock, Preserve) {
        PREP, 32
      }
      // CRU_CLKGATE_CON75 (0xFD7C0000 + 0x800 + 75 * 4).  Read only.
      OperationRegion (CRUG, SystemMemory, 0xFD7C092C, 0x4)
      Field (CRUG, DWordAcc, NoLock, Preserve) {
        GT75, 32
      }

      Method (_STA, 0, Serialized) {
        If (((PREP & 0x01000000) == 0) || ((PIDL & 0x00080000) != 0) || ((GT75 & 0xF) != 0)) {
          Return (0x0)
        }
        Return (0xF)
      }

      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE2D0000, 0x4000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 236 }
      })

      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package () { "compatible", Package () { "rockchip,rk3588-dw-mshc" } },
          Package () { "fifo-depth", 0x100 },
          Package () { "max-frequency", 50000000 },
          Package () { "bus-width", 4 },
          Package () { "cap-sd-highspeed", 1 },
          Package () { "cap-sdio-irq", 1 },
          Package () { "non-removable", 1 },
          Package () { "no-sd", 1 },
          Package () { "no-mmc", 1 },
          Package () { "no-1-8-v", 1 },
        }
      })

      // The card.  Windows finds its functions from the card itself.
      Device (WLAN) {
        Name (_ADR, 0)
        Method (_RMV) { Return (0) }
      }
    }
  }
}
