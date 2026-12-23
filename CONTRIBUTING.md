# How to help

English | [简体中文](CONTRIBUTING.zh-CN.md)

You can build this firmware on a normal PC in a few minutes, and a board
survives a bad build: the chip can always be written again over USB.

This is a fork of [edk2-porting/edk2-rk3588](https://github.com/edk2-porting/edk2-rk3588).
Something about the JLCLab (LCKFB) TaishanPi 4M, the Orange Pi 5 Pro, Windows'
GPU, NPU and video devices or the Chinese menus belongs here. A change that
helps every RK3588 board is welcome in either place, and reaches more people
there.

## Get it and build it

You need Ubuntu or Debian (WSL works), an x86-64 or ARM64 computer and 2 GB of
disk.

```sh
sudo apt install git build-essential gcc-aarch64-linux-gnu acpica-tools \
    python3-pyelftools uuid-dev device-tree-compiler
git clone https://github.com/gahingwoo/edk2-rk3588
cd edk2-rk3588
git submodule update --init --depth 1             # these two: 2 minutes
git -C edk2 submodule update --init --depth 1
./build.sh --device tspi-4m --release Release --extras    # 2 to 10 minutes
```

The image is `RK3588_NOR_FLASH.img`. The other boards are the files in
`configs/`. `--extras` adds the on-screen keyboard, the Chinese menus and the
debug report.

## Test it, without a board

```sh
tests/run.sh          # ACPI tables, platform files, driver logic: 1 minute
```

You changed an ACPI table on purpose? The test says how to accept that:
[tests](tests/README.md).

## Try it on a board

Only on the board it was built for: voltages differ. Boards that start from an
SD card: write the image to a card (balenaEtcher, `dd`) and leave the rest
alone.

On the TaishanPi 4M the firmware is on the eMMC. From a Linux running on the
board, this replaces it and keeps the partitions and the settings:

```sh
lsblk     # which one is the eMMC? here mmcblk0
sudo dd if=RK3588_NOR_FLASH.img of=/dev/mmcblk0 bs=512 skip=64 seek=64 conv=notrunc,fsync
```

**It does not start:** hold MSK, press RST, let go of MSK after two seconds.
The board is now in MaskROM, which is in the chip, and
[Maskrom Studio](https://github.com/gahingwoo/maskrom-studio) writes the
released firmware back ("keep the partition table"). Try that way once before
you need it. Other boards: their maker's page on MaskROM. What the board says
on its serial console (1500000 baud) is the best thing to put in a question.

## Send a pull request

`git commit -s`, push, open it against `master`, and look that the base says
**gahingwoo/edk2-rk3588**. GitHub gives you one fork for this whole family: if
you have one of edk2-porting's repository, push your branch there. One topic
each; a draft with a question is fine. Say whether it ran on a board, and
which; "not tested on a board" is a fine answer. Name the source of code or
register values from elsewhere (Linux, U-Boot, a manual).

The quick tests take 2 minutes; then the boards you changed are built, about 7
minutes each, and the images are at the run, ready to flash. When GitHub is
busy it waits longer. Your first pull request waits for a maintainer to start
the checks.

`-s` adds a Signed-off-by line: you wrote this or may pass it on
([DCO](https://developercertificate.org/)). Forgot it?
`git rebase --signoff origin/master`. You stay the author of your commits.

## Where things are

Below `edk2-rockchip/`:

| You want to change | Look in |
| --- | --- |
| Something on one board only: pins, power, screen | `Platform/<vendor>/<board>/` |
| A setting in the menu | `Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/` |
| What Windows sees | `Silicon/Rockchip/RK3588/AcpiTables/`, the board's `AcpiTables/` |
| What Linux sees | `Silicon/Rockchip/RK3588/Drivers/FdtPlatformDxe/`, and `devicetree/` at the top |
| The picture before the system starts | `Silicon/Rockchip/Drivers/Vop2Dxe/`, `Silicon/Rockchip/Library/DisplayLib/` |
| Fan, clocks, voltages | `Silicon/Rockchip/RK3588/Drivers/RK3588Dxe/FanControl.c`, `CpuPerformance.c` |

How the parts fit together: [overview](docs/dev/overview.md).
