# 参与进来

[English](CONTRIBUTING.md) | 简体中文

在普通电脑上几分钟就能编译这个固件；编坏了也不会毁掉板子，芯片随时可以通过 USB 重新写入。

本仓库是 [edk2-porting/edk2-rk3588](https://github.com/edk2-porting/edk2-rk3588) 的 fork。和嘉立创泰山派 4M（TaishanPi 4M）、Orange Pi 5 Pro、Windows 的 GPU、NPU、视频设备或中文菜单有关的改动放在这里。对所有 RK3588 板子都有用的改动，两边都欢迎，提给上游能帮到更多人。

## 下载和编译

需要 Ubuntu 或 Debian（WSL 也可以），x86-64 或 ARM64 电脑，2 GB 磁盘。

```sh
sudo apt install git build-essential gcc-aarch64-linux-gnu acpica-tools \
    python3-pyelftools uuid-dev device-tree-compiler
git clone https://github.com/gahingwoo/edk2-rk3588
cd edk2-rk3588
git submodule update --init --depth 1             # 这两条共 2 分钟
git -C edk2 submodule update --init --depth 1
./build.sh --device tspi-4m --release Release --extras    # 2 到 10 分钟
```

映像是 `RK3588_NOR_FLASH.img`。其他板子见 `configs/` 里的文件名。`--extras` 会加上屏幕键盘、中文菜单和调试报告。

## 测试，不需要板子

```sh
tests/run.sh          # ACPI 表、平台文件、驱动逻辑：1 分钟
```

是有意改 ACPI 表的？测试会告诉你怎样接受这个改动，见[测试说明](tests/README.md)（英文）。

## 在板子上试

只刷到对应的板子上：不同板子的电压不一样。能从 SD 卡启动的板子，把映像写到卡上（balenaEtcher、`dd`），其他存储不用动。

泰山派 4M 的固件在 eMMC 上。在板子上的 Linux 里运行下面的命令，只替换固件，分区和设置都保留：

```sh
lsblk     # 哪个是 eMMC？这里是 mmcblk0
sudo dd if=RK3588_NOR_FLASH.img of=/dev/mmcblk0 bs=512 skip=64 seek=64 conv=notrunc,fsync
```

**启动不了：**按住 MSK，按一下 RST，两秒后松开 MSK。板子就进入了芯片自带的 MaskROM，用 [Maskrom Studio](https://github.com/gahingwoo/maskrom-studio) 写回正式版固件（选“保留分区表”那一项）。建议先练一次再动手。其他板子请看厂商的 MaskROM 说明。提问时最有用的是串口输出（波特率 1500000）。

## 提交 PR

`git commit -s`，推送，向 `master` 开 PR，注意目标仓库要是 **gahingwoo/edk2-rk3588**。GitHub 对同一系列仓库只允许一个 fork：如果你已经 fork 了 edk2-porting 的仓库，把分支推到那里就行。一个 PR 只做一件事；带着问题的草稿也可以。写明有没有在板子上跑过、哪块板；“没有上板测试”也完全可以。代码或寄存器数值来自别处（Linux、U-Boot、手册）的，写上出处。

快速测试 2 分钟；然后编译你改到的板子，每块约 7 分钟，编好的映像在那次运行里，可以直接刷。GitHub 繁忙时要多等一会儿。第一次提 PR 要等维护者点一下才开始检查。

`-s` 会加一行 Signed-off-by，意思是代码是你写的，或者你有权提交（[DCO](https://developercertificate.org/)）。忘了加？`git rebase --signoff origin/master`。提交的作者始终是你。

## 代码在哪里

都在 `edk2-rockchip/` 下面：

| 想改什么 | 看哪里 |
| --- | --- |
| 只和一块板子有关：引脚、供电、屏幕 | `Platform/<vendor>/<board>/` |
| 菜单里的某个设置 | `Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/` |
| Windows 看到的硬件 | `Silicon/Rockchip/RK3588/AcpiTables/`，板子的 `AcpiTables/` |
| Linux 看到的硬件 | `Silicon/Rockchip/RK3588/Drivers/FdtPlatformDxe/`，以及最上层的 `devicetree/` |
| 系统启动前的画面 | `Silicon/Rockchip/Drivers/Vop2Dxe/`、`Silicon/Rockchip/Library/DisplayLib/` |
| 风扇、频率、电压 | `Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/FanControl.c`、`CpuPerformance.c` |

各部分怎样配合：[overview](docs/dev/overview.md)（英文）。
