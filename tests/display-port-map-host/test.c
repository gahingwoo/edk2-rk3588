// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * DisplayPortMap.h on the host.  The expected register values are written
 * out here by hand from Linux (rockchip_vop2_reg.c, clk-rk3588.c) and are
 * the ones wddm-mali's four display mode expects.
 */
#include <stdio.h>
#include <stdint.h>

typedef uint8_t   UINT8;
typedef uint16_t  UINT16;
typedef uint32_t  UINT32;
typedef uint8_t   BOOLEAN;
#include <Library/DisplayPortMap.h>

static int fails, checks;

#define EQ(a, b)                                                               \
    do {                                                                       \
        unsigned long long a_ = (a), b_ = (b);                                 \
        checks++;                                                              \
        if (a_ != b_) {                                                        \
            fails++;                                                           \
            printf("FAIL line %d: %s is 0x%llx, not 0x%llx\n", __LINE__, #a, a_, b_); \
        }                                                                      \
    } while (0)

int main(void)
{
    static const DPM_CON_BITS gates[] = DPM_GATES, resets[] = DPM_RESETS;
    const dpm_u32 all[] = { VOP_OUTPUT_IF_HDMI0, VOP_OUTPUT_IF_HDMI1, VOP_OUTPUT_IF_DP0,
                            VOP_OUTPUT_IF_MIPI0, VOP_OUTPUT_IF_MIPI1 };
    dpm_u32 seen = 0, d;

    /* One port: VP2 for everything, anything may be copied. */
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 5; j++) {
            EQ(DpmPort(DPM_LAYOUT_ONE_PORT, all[i]), 2);
            EQ(DpmMayCopy(DPM_LAYOUT_ONE_PORT, all[i], all[j]), 1);
        }

    /* Four ports. */
    EQ(DpmPort(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_HDMI0), 0);
    EQ(DpmPort(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_DP0), 1);
    EQ(DpmPort(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_HDMI1), 2);
    EQ(DpmPort(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_MIPI0), 3);
    EQ(DpmPort(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_MIPI1), 3);
    for (dpm_u32 p = 0; p < DPM_PORTS; p++)
        seen |= 1u << DpmWindow(p);
    EQ(seen, 0xF);
    EQ(DpmWindow(2), 3);
    EQ(DpmWindow(3), 2);

    EQ(DpmLayerSel(), 0x46571302);
    EQ(DpmPortSel(), 0xB4B47531);
    EQ(DpmBgDelay(0), 54);
    EQ(DpmBgDelay(1), 54);
    EQ(DpmBgDelay(2), 52);
    EQ(DpmBgDelay(3), 52);

    /* A panel's timing stays off monitors and the other way round. */
    EQ(DpmMayCopy(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_MIPI1, VOP_OUTPUT_IF_HDMI0), 0);
    EQ(DpmMayCopy(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_HDMI0, VOP_OUTPUT_IF_MIPI1), 0);
    EQ(DpmMayCopy(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_MIPI1, VOP_OUTPUT_IF_DP0), 0);
    EQ(DpmMayCopy(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_HDMI0, VOP_OUTPUT_IF_HDMI1), 1);
    EQ(DpmMayCopy(DPM_LAYOUT_FOUR_PORTS, VOP_OUTPUT_IF_HDMI1, VOP_OUTPUT_IF_DP0), 1);

    /* The 71 MHz panel: 639 MHz / 9, as DCLK_VOP2_SRC has it today. */
    d = DpmV0pllDiv(71000000, DPM_VOP3_MAX_DIV);
    EQ(d, 9);
    EQ(DpmClksel113(d), 0x01FF0108);
    EQ(DpmV0pllDiv(594000000, DPM_VOP1_SRC_MAX_DIV), 2);
    EQ(DpmV0pllDiv(600000000, DPM_VOP1_SRC_MAX_DIV), 1);
    EQ(DpmV0pllDiv(25175000, DPM_VOP1_SRC_MAX_DIV), 24);
    EQ(DpmV0pllDiv(10000000, DPM_VOP1_SRC_MAX_DIV), 0);
    EQ(DpmV0pllDiv(0, DPM_VOP1_SRC_MAX_DIV), 0);
    /* Every rate the GOP takes: the PLL stays in its range and 32 bits. */
    for (dpm_u32 k = VOP_PIXEL_CLOCK_MIN; k <= VOP_PIXEL_CLOCK_MAX; k += 25) {
        d = DpmV0pllDiv(k * 1000, DPM_VOP1_SRC_MAX_DIV);
        uint64_t pll = (uint64_t)d * k * 1000;
        if (d == 0 || pll < 600000000 || pll > 1200000000)
            EQ(k, 0);
        checks++;
    }

    /* CLKSEL_CON(112): VP0 [8:7], VP1 [10:9], VP2 [12:11]; 111: VP1 src. */
    EQ(DpmClksel112(0, 1), 0x01800080);
    EQ(DpmClksel112(1, 0), 0x06000000);
    EQ(DpmClksel112(2, 2), 0x18001000);
    EQ(DpmClksel111Vop1(5), 0xFE008800);

    /* One entry per register. */
    for (unsigned i = 1; i < sizeof(gates) / sizeof(gates[0]); i++)
        EQ(gates[i].Con > gates[i - 1].Con, 1);
    for (unsigned i = 1; i < sizeof(resets) / sizeof(resets[0]); i++)
        EQ(resets[i].Con > resets[i - 1].Con, 1);

    printf("display-port-map-host: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
