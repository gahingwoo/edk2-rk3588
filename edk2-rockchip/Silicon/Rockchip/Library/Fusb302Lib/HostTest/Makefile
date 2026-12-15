# Fusb302Lib's PD and DisplayPort Alt Mode arithmetic (UsbPdDp.h) and the
# RK3588 USBDP PHY's USB-C lane mapping (UsbDpTypecMap.h) on the host.
# `make run`.  Not part of the EDK2 build.
CFLAGS ?= -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS += -std=gnu11 -Wall -Wextra -Werror
HDR = ../UsbPdDp.h ../../../RK3588/Drivers/UsbDpPhyDxe/UsbDpTypecMap.h

usbcdp-host: test.c $(HDR)
	$(CC) $(CFLAGS) -o $@ test.c

run: usbcdp-host
	./usbcdp-host

clean:
	rm -f usbcdp-host
