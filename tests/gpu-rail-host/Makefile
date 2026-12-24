# SPDX-License-Identifier: BSD-2-Clause-Patent
# RK3588Dxe's GpuClockLimit.h (the "GPU clock limit" decisions) on a PC. `make run`.
DRV = ../../edk2-rockchip/Silicon/Rockchip/RK3588/Drivers/RK3588Dxe
CFLAGS = -std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined

run: gpu-rail-host
	./gpu-rail-host

gpu-rail-host: test.c $(DRV)/GpuClockLimit.h
	$(CC) $(CFLAGS) -I$(DRV) -o $@ test.c

clean:
	rm -f gpu-rail-host
