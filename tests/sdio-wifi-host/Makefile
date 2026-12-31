# SPDX-License-Identifier: BSD-2-Clause-Patent
# RK3588Dxe's SdioWifi.c, with the OsHandover.c that undoes it, against
# made-up pins, clocks, PD_SDIO and RTC of the Orange Pi 5 Pro. `make run`.
# The EDK2 headers come from ../fwcheck (EDK2_DIR to use a tree you have).
RK    = ../../edk2-rockchip/Silicon/Rockchip
DRV   = $(RK)/RK3588/Drivers/RK3588Dxe
SRC   = $(DRV)/OsHandover.c $(DRV)/SdioWifi.c
EDK2 := $(shell python3 -B ../fwcheck/acpi.py headers)
ARCH := $(if $(filter aarch64 arm64,$(shell uname -m)),AArch64,X64)
CFLAGS = -std=gnu11 -O1 -g -w -DMDEPKG_NDEBUG -fshort-wchar -fno-builtin \
	-include Uefi.h -include Library/PcdLib.h -include Library/DebugLib.h -include pcd.h -include options.h \
	-ffunction-sections -fdata-sections \
	-I. -I$(DRV) -I$(RK)/Include -I$(RK)/RK3588/Include \
	-I$(EDK2)/MdePkg/Include -I$(EDK2)/MdePkg/Include/$(ARCH) \
	-I$(EDK2)/MdeModulePkg/Include -I$(EDK2)/EmbeddedPkg/Include -I$(EDK2)/ArmPkg/Include

run: sdio-wifi-host
	./sdio-wifi-host

# Only the functions the test calls are linked; the rest needs EDK2.
sdio-wifi-host: test.c options.h pcd.h $(SRC) $(DRV)/OsHandover.h $(DRV)/SdioWifi.h
	$(CC) $(CFLAGS) -Wl,--gc-sections -o $@ test.c $(SRC)

pcd.h: ../fwcheck/config.toml ../../edk2-rockchip/Platform/OrangePi/OrangePi5Pro/OrangePi5Pro.dsc
	python3 -B ../fwcheck/acpi.py pcds orangepi-5pro > $@

clean:
	rm -f sdio-wifi-host pcd.h
