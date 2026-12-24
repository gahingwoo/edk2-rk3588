# SPDX-License-Identifier: BSD-2-Clause-Patent
# The TaishanPi 4M's USB-C port as a USB device (UsbDevicePort.c): the order
# of the steps, and every step that can fail, over a made-up board. `make run`.
CFLAGS ?= -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS += -std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter
S   = ../../edk2-rockchip/Silicon/Rockchip
DRV = $(S)/RK3588/Drivers/UsbDpPhyDxe
SRC = $(DRV)/UsbDevicePort.c $(DRV)/UsbcDp.h $(DRV)/UsbDpTypecMap.h \
      $(S)/Include/Protocol/UsbDevicePort.h $(S)/Include/Protocol/UsbDiskAuto.h

run: usb-device-port-host
	./usb-device-port-host

# The firmware's own files, without their EDK2 includes: shim.h has those.
usb-device-port-host: test.c shim.h $(SRC)
	rm -rf gen && mkdir gen
	for f in $(SRC); do sed '/^#include </d' $$f > gen/$$(basename $$f .h)$$(case $$f in */Protocol/*) echo Protocol.h;; *.h) echo .h;; esac); done
	$(CC) $(CFLAGS) -I. -Igen -o $@ test.c

clean:
	rm -rf usb-device-port-host gen
