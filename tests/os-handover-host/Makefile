# SPDX-License-Identifier: BSD-2-Clause-Patent
# RK3588Dxe's OsHandover.c with Gpu.c, Npu.c, Vdec.c and Venc.c against a
# made-up PMU, CRU and NPU rail. `make run`. SdioWifi.c is in it because this
# board has no such module: it may not touch a register (../sdio-wifi-host).
# The EDK2 headers come from ../fwcheck (EDK2_DIR to use a tree you have).
RK    = ../../edk2-rockchip/Silicon/Rockchip
DRV   = $(RK)/RK3588/Drivers/RK3588Dxe
SRC   = $(DRV)/OsHandover.c $(DRV)/Gpu.c $(DRV)/Npu.c $(DRV)/Vdec.c $(DRV)/Venc.c $(DRV)/SdioWifi.c
EDK2 := $(shell python3 -B ../fwcheck/acpi.py headers)
ARCH := $(if $(filter aarch64 arm64,$(shell uname -m)),AArch64,X64)
CFLAGS = -std=gnu11 -O1 -g -w -DMDEPKG_NDEBUG -fshort-wchar -fno-builtin \
	-include Uefi.h -include Library/PcdLib.h -include Library/DebugLib.h -include pcd.h -include options.h \
	-ffunction-sections -fdata-sections \
	-I. -I$(DRV) -I$(RK)/Include -I$(RK)/RK3588/Include \
	-I$(EDK2)/MdePkg/Include -I$(EDK2)/MdePkg/Include/$(ARCH) \
	-I$(EDK2)/MdeModulePkg/Include -I$(EDK2)/EmbeddedPkg/Include -I$(EDK2)/ArmPkg/Include

run: os-handover-host
	./os-handover-host

# Only the functions the test calls are linked; the rest needs EDK2.
os-handover-host: test.c options.h pcd.h $(SRC) $(DRV)/OsHandover.h $(DRV)/Npu.h
	$(CC) $(CFLAGS) -Wl,--gc-sections -o $@ test.c $(SRC)

pcd.h: ../fwcheck/config.toml
	python3 -B ../fwcheck/acpi.py pcds tspi-4m > $@

clean:
	rm -f os-handover-host pcd.h
