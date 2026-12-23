# SPDX-License-Identifier: BSD-2-Clause-Patent
# Video port, window, overlay and clock values per output (DisplayPortMap.h), on the host. `make run`.
CFLAGS ?= -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS += -std=gnu11 -Wall -Wextra -Werror -I$(S)/Include
S = ../../edk2-rockchip/Silicon/Rockchip
HDR = $(S)/Include/Library/DisplayPortMap.h $(S)/Include/RockchipDisplay.h

display-port-map-host: test.c $(HDR)
	$(CC) $(CFLAGS) -o $@ test.c

run: display-port-map-host
	./display-port-map-host

clean:
	rm -f display-port-map-host
