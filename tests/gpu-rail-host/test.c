// SPDX-License-Identifier: BSD-2-Clause-Patent
/* The "GPU clock limit" decisions: nothing is asked of the rail with the
 * option off, nothing above the OPP table or the regulator's range can be
 * written, and 1 GHz is granted only on an exact read-back. */
#include <stdio.h>
#include "GpuClockLimit.h"

static int checks, failed;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failed++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    unsigned mhz, uv;
    int restore;

    /* The limits themselves. */
    CHECK(GPU_RAIL_1GHZ_UV <= GPU_RAIL_OPP_MAX_UV && GPU_RAIL_OPP_MAX_UV <= GPU_RAIL_DT_MAX_UV, "850 <= 850 <= 950 mV");
    CHECK(GpuOppMicrovolts(1000) == 850000 && GpuOppMicrovolts(900) == 800000 && GpuOppMicrovolts(800) == 750000,
          "the three top points");
    CHECK(GpuOppMicrovolts(750) == 750000 && GpuOppMicrovolts(1001) == 0, "750 on the 800 point, nothing above 1 GHz");
    CHECK(GpuRailVsel(750000) == 0x28 && GpuRailVsel(850000) == 0x38, "VSEL of 750 and 850 mV");

    /* Off, or any value that is not the 1 GHz one: the rail is not asked for. */
    for (unsigned opt = 0; opt < 256; opt++) {
        if (opt == GPU_CLOCK_LIMIT_1000MHZ)
            continue;
        CHECK(GpuRailTargetUv(opt) == 0, "option %u writes nothing", opt);
        CHECK(!GpuClockLimitGrant(opt, 1, 0x38, &mhz, &uv, &restore) && mhz == 750 && uv == 750000 && !restore,
              "option %u: 750 MHz, 750 mV, no write back", opt);
    }

    /* No voltage outside the limits is writable, whatever is asked. */
    for (unsigned v = 0; v <= 2000000; v += 250) {
        if (GpuRailWritable(v))
            CHECK(v >= 550000 && v <= 850000 && (v - 500000) % 6250 == 0, "%u uV writable", v);
    }
    CHECK(GpuRailWritable(850000) && GpuRailWritable(750000), "the two values used are writable");
    CHECK(!GpuRailWritable(856250) && !GpuRailWritable(950000) && !GpuRailWritable(543750), "just outside");
    CHECK(GpuRailTargetUv(GPU_CLOCK_LIMIT_1000MHZ) == 850000, "1 GHz asks 850 mV");

    /* 1 GHz: only the exact read-back grants it. */
    CHECK(GpuClockLimitGrant(1, 1, 0x38, &mhz, &uv, &restore) && mhz == 1000 && uv == 850000 && !restore, "granted");
    for (unsigned vsel = 0; vsel < 256; vsel++) {
        if (vsel == 0x38)
            continue;
        CHECK(!GpuClockLimitGrant(1, 1, vsel, &mhz, &uv, &restore) && mhz == 750 && uv == 750000 && restore,
              "read-back 0x%x refused and the rail put back", vsel);
    }
    CHECK(!GpuClockLimitGrant(1, 0, 0x38, &mhz, &uv, &restore) && mhz == 750 && restore, "an unreadable PMIC refused");

    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
