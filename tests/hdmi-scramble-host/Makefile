# SPDX-License-Identifier: BSD-2-Clause-Patent
# DwHdmiQpLib.c against made-up HDMI controllers and monitors. `make run`.
# The EDK2 headers come from ../fwcheck (EDK2_DIR to use a tree you have).
RK    = ../../edk2-rockchip/Silicon/Rockchip
SRC   = $(RK)/Library/DisplayLib/DwHdmiQpLib.c
EDK2 := $(shell python3 -B ../fwcheck/acpi.py headers)
ARCH := $(if $(filter aarch64 arm64,$(shell uname -m)),AArch64,X64)
# One calling convention on X64 too: the driver leaves EFIAPI out in places,
# which is the same on the board.
CFLAGS = -std=gnu11 -O1 -g -w -DEFIAPI= -DNO_MSABI_VA_FUNCS -fshort-wchar -fno-builtin \
	-include Uefi.h -include Library/PcdLib.h -include Library/DebugLib.h -include pcd.h -ffunction-sections -fdata-sections \
	-I$(RK)/Library/DisplayLib -I$(RK)/Include -I$(RK)/RK3588/Include \
	-I$(EDK2)/MdePkg/Include -I$(EDK2)/MdePkg/Include/$(ARCH) \
	-I$(EDK2)/MdeModulePkg/Include -I$(EDK2)/EmbeddedPkg/Include -I$(EDK2)/ArmPkg/Include

run: hdmi-scramble-host
	./hdmi-scramble-host

# Only the functions the test calls are linked; the rest needs EDK2.
hdmi-scramble-host: test.c pcd.h $(SRC) $(RK)/Include/Library/DwHdmiQpLib.h
	$(CC) $(CFLAGS) -Wl,--gc-sections -o $@ test.c $(SRC)

# RK3588Dxe works the mask of the connectors out at run time: all of them here.
pcd.h: ../fwcheck/config.toml
	python3 -B ../fwcheck/acpi.py pcds tspi-4m > $@
	printf '#undef _PCD_GET_MODE_32_PcdDisplayConnectorsMask\n#define _PCD_GET_MODE_32_PcdDisplayConnectorsMask 0xffffffff\n' >> $@

clean:
	rm -f hdmi-scramble-host pcd.h
