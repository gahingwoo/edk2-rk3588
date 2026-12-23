# Overview

```
 BootROM        in the chip, never changes; MaskROM is its USB mode
   v
 SPL            sets up the RAM                    misc/rkbin, misc/rk3588_spl_v1.12.bin
   v
 BL31           Arm's secure firmware              arm-trusted-firmware
   v
 EDK2           menus, drivers, boot manager       edk2-rockchip, on top of edk2
   |
   +-- hands Windows ACPI tables     RK3588/AcpiTables and the board's
   +-- hands Linux a device tree     devicetree/, FdtPlatformDxe
   v
 Windows, Linux, BSD, ESXi
```

| Folder | What it is |
| --- | --- |
| `edk2-rockchip/Platform` | one folder per board: what differs between boards |
| `edk2-rockchip/Silicon/Rockchip/RK3588` | everything the chip decides: memory map, clocks, ACPI, setup menu |
| `edk2-rockchip/Silicon/Rockchip` | drivers for blocks that other Rockchip chips have too |
| `configs` | one small file per board, read by `build.sh` |
| `edk2-ui-patches` | our changes to EDK2's own menus, applied with `--extras` |
| `edk2-extras` | on-screen keyboard, Chinese font, screenshots, debug report; [its own repository](https://github.com/gahingwoo/edk2-extras) |
| `edk2`, `edk2-platforms`, `edk2-non-osi`, `arm-trusted-firmware`, `misc/rkbin` | other projects as submodules. `build.sh` patches and resets some of them, so edits in there are lost |

## How a board is put together

`configs/tspi-4m.conf` names a `.dsc` file. The `.dsc` lists the board's
drivers and sets defaults (the `Pcd` lines), and includes
`RK3588Platform.dsc.inc` or `RK3588SPlatform.dsc.inc` for all that is shared.
The `.fdf` files say what goes into the image.

`build.sh` builds BL31, then EDK2, puts both into one FIT image and writes
that behind the SPL into `RK3588_NOR_FLASH.img`. The sectors are in the
[README](../../README.md#flash-layout). The saved settings lie after the end
of the image, so an update keeps them.

## Where to start reading

1. `edk2-rockchip/Platform/LCKFB/TaishanPi4M/TaishanPi4M.dsc`, or your
   board's.
2. The board's `Library/RockchipPlatformLib/`: pins and power, in plain C.
3. `edk2-rockchip/Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/`: runs early and
   applies the settings of the menu.
