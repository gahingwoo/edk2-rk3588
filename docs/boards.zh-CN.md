# 可以直接用于 Windows 的固件

[English](../README.md#ready-images-for-windows) | 简体中文

这个分支的固件已经打开了 [woa-rockchip 的 Windows 驱动](https://github.com/gahingwoo/woa-rockchip)需要的功能：GPU、视频解码、USB 2.0 接口，以及供电芯片已经确认的板子上的 NPU。不用自己编译，也不用改设置。

<!-- boards -->
| 板子 | 固件名 | GPU | 视频解码 | NPU |
| --- | --- | --- | --- | --- |
| ameriDroid Indiedroid Nova | `indiedroid-nova` | 有 | 有 | 有，750 MHz |
| BuzzTV PowerStation 6 | `powerstation-6` | 有 | 有 | 无 (1) |
| Firefly AIO-3588Q | `aio-3588q` | 有 | 有 | 无 (1) |
| Firefly ITX-3588J | `itx-3588j` | 有 | 有 | 无 (3) |
| Firefly ROC-RK3588S-PC | `roc-rk3588s-pc` | 有 | 有 | 有，750 MHz |
| FriendlyElec NanoPC CM3588-NAS | `nanopc-cm3588-nas` | 有 | 有 | 无 (3) |
| FriendlyElec NanoPC T6 | `nanopc-t6` | 有 | 有 | 有，750 MHz |
| FriendlyElec NanoPi M6 | `nanopi-m6` | 有 | 有 | 有，750 MHz |
| FriendlyElec NanoPi R6C | `nanopi-r6c` | 有 | 有 | 有，750 MHz |
| FriendlyElec NanoPi R6S | `nanopi-r6s` | 有 | 有 | 有，750 MHz |
| Fyde Innovations Fydetab Duo | `fydetab-duo` | 有 | 有 | 无 (1) |
| Hinlink H88K | `h88k` | 有 | 有 | 无 (1) |
| JLCLab (LCKFB) TaishanPi 4M | `tspi-4m` | 有 | 有 | 有，1 GHz |
| Khadas Edge2 | `edge2` | 有 | 有 | 无 (2) |
| Mekotronics R58 Mini | `r58-mini` | 有 | 有 | 无 (1) |
| Mekotronics R58X | `r58x` | 有 | 有 | 无 (1) |
| Mixtile Blade 3 | `blade3` | 有 | 有 | 无 (1) |
| Orange Pi 5 | `orangepi-5` | 有 | 有 | 有，750 MHz |
| Orange Pi 5 Plus | `orangepi-5plus` | 有 | 有 | 有，750 MHz |
| Orange Pi 5 Pro | `orangepi-5pro` | 有 | 有 | 有，750 MHz |
| Radxa ROCK 5 ITX | `rock-5-itx` | 有 | 有 | 有，750 MHz |
| Radxa ROCK 5 Model A | `rock-5a` | 有 | 有 | 有，750 MHz |
| Radxa ROCK 5 Model B | `rock-5b` | 有 | 有 | 有，750 MHz |
| Radxa ROCK 5 Model B Plus | `rock-5bplus` | 有 | 有 | 有，750 MHz |
| Station PC Station M3 | `station-m3` | 有 | 有 | 有，750 MHz |

1. 主线 Linux 没有这块板子的设备树
2. 它在主线 Linux 的设备树里没有写 NPU 的供电芯片
3. 固件没有设置 NPU 供电芯片所在 I2C 总线的引脚
<!-- /boards -->

NPU 的时钟可以自己选：`Platform Configuration`->`ACPI / Device Tree`->`NPU Clock`。1 GHz 更快，NPU 电压会从 800 mV 升到 850 mV。只有泰山派 4M 默认使用 1 GHz。

所有板子的固件都会让 Windows 在 105 C 时关机，到 110 C 时芯片会复位。

我们只测试过泰山派 4M。Orange Pi 5 Pro 由一位贡献者反馈可以使用。其他板子的固件用同一份代码编译，但我们没有在板子上运行过。**刷写之前，请先确认自己能把原来的固件写回去：**留好原固件，并且知道板子怎样进入 MaskROM 模式。

1. 下载自己板子的固件，只能用自己板子的：不同板子的电压可能不同。不需要 GitHub 账号。
   * [最新正式版](https://github.com/gahingwoo/edk2-rk3588/releases/latest)：`<固件名>_UEFI_Release_<版本>.img`。v1.1-tspi4m.3 和更早的版本只有泰山派 4M。
   * [最新测试版](https://github.com/gahingwoo/edk2-rk3588/releases/tag/ci)：`<固件名>_UEFI_CI_<提交>.img`，每次改动都会替换。

   `SHA256SUMS.txt` 是校验值，`FEATURES.json` 写着每个固件支持什么。
2. 刷写固件：
   * SD 卡或可拆下的 eMMC 模块：用 balenaEtcher 或 `dd` 写入整个文件。这会清除里面的数据。
   * SPI NOR 或焊在板上的 eMMC：用 RKDevTool，或者在板子上运行的 Linux 里写入，见 [Flash the firmware](../README.md#3-flash-the-firmware)（英文）。
   * 盘里已经装了系统，只更新固件：

     ```sh
     dd if=固件.img of=目标盘 bs=512 skip=64 seek=64 conv=notrunc
     ```
   * 泰山派 4M：用 [Maskrom Studio](https://github.com/gahingwoo/maskrom-studio)，选“UEFI 固件，保留分区表”。
3. 在 Windows 11 里安装驱动：[步骤](https://github.com/gahingwoo/wddm-mali/blob/main/docs/RK3588-OTHER-BOARDS.zh-CN.md)。

更新固件时设置会保留，以前关掉的选项也保持关闭。Windows 里看不到某个设备时，请看 `Platform Configuration`->`ACPI / Device Tree`：`Config Table Mode` 要是 `ACPI` 或 `Both`，显卡驱动、视频解码和 NPU 的选项要打开。
