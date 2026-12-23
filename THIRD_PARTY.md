# What the firmware images contain

Most of the code is BSD-2-Clause-Patent, like EDK II. An image also holds
the parts below. The texts are in [LICENSES.txt](LICENSES.txt).

| Part | Source | Licence |
|---|---|---|
| EDK II, edk2-platforms | the submodules, with `edk2-ui-patches` | BSD-2-Clause-Patent; OpenSSL inside EDK II is Apache-2.0 |
| BL31 | Trusted Firmware-A, the `arm-trusted-firmware` submodule with `arm-trusted-firmware-patches` | BSD-3-Clause |
| DDR init blob | Rockchip's rkbin, the `misc/rkbin` submodule | Rockchip's rkbin licence |
| BL32 (OP-TEE) | Rockchip's build of OP-TEE, from rkbin | rkbin licence; OP-TEE is BSD-2-Clause |
| U-Boot SPL, all boards but the TaishanPi 4M | `misc/rk3588_spl_v1.12.bin`, Rockchip's build `2017.09-g5f53abfa1e-221223` | GPL-2.0-or-later. Its source is Rockchip's U-Boot, <https://github.com/rockchip-linux/u-boot> |
| U-Boot SPL of the TaishanPi 4M in the releases | [gahingwoo/u-boot](https://github.com/gahingwoo/u-boot) branch `tspi4m-armbian-once`, commit `724b90236f0890bfca8b1e9a4b0c3d9617ce59f8`, with the DDR init blob v1.24. It is not in this repository (`configs/tspi-4m.conf`) | GPL-2.0-or-later |
| Display code | `edk2-rockchip/Silicon/Rockchip/Library/DisplayLib`, from Linux and Rockchip's U-Boot | GPL-2.0-or-later, MIT |
| USBDP PHY driver | `edk2-rockchip/Silicon/Rockchip/RK3588/Drivers/UsbDpPhyDxe`, from U-Boot | GPL-2.0-or-later |
| NOR flash and FSPI code | `edk2-rockchip/Silicon/Rockchip`: `Drivers/NorFlashDxe`, `Library/FspiLib` and headers, Rockchip | BSD-3-Clause |
| x86 emulator, `X86EmulatorDxe` | the `edk2-non-osi` submodule, a build of [intel/MultiArchUefiPkg](https://github.com/intel/MultiArchUefiPkg) `93f4a2f` and [intel/unicorn-for-efi](https://github.com/intel/unicorn-for-efi) `6acd078` | GPL-2.0 (its LICENSE file); the INF says LGPL-2.0-or-later |
| AMD display drivers, `Arm64Gop_1_68.efi`, `ARM64Gop_2_10.efi` | `edk2-rockchip-non-osi/Drivers/AMD/Gop`, AMD binaries | none stated |
| Mainline device trees | Linux, `devicetree/mainline` | GPL-2.0-or-later OR MIT |
| Vendor device trees | [devicetree/vendor](devicetree/vendor/README.md), which names each source | GPL-2.0-only |
| On-screen keyboard, Debug Report, Chinese glyphs, LodePNG | the `edk2-extras` submodule | BSD-2-Clause-Patent; GNU Unifont glyphs OFL-1.1 OR GPL-2.0-or-later WITH Font-exception-2.0; LodePNG Zlib |
| Board makers' logos | `edk2-rockchip/Platform` | the makers' trademarks |

The source of a release is the tag of the same name.
