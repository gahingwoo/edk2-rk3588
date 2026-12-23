/** @file
 *
 *  Which VOP2 video port and window each output of the RK3588 uses, and the
 *  register values that follow from it.  The one place to change it.  Plain C
 *  with no EDK2 header, so that tests/display-port-map-host can check it.
 *
 *  One port (the default): every output is on VP2 through Esmart2, one
 *  display at a time.
 *
 *  Four ports ("Four Displays (experimental)" in setup): each output has a
 *  port of its own, for an OS driver that runs all four at once:
 *
 *    HDMI0      VP0  Esmart0  clock from the HDMI0 PHY's PLL
 *    DP0        VP1  Esmart1  dclk_vop1_src
 *    HDMI1      VP2  Esmart3  clock from the HDMI1 PHY's PLL
 *    DSI panel  VP3  Esmart2  V0PLL
 *
 *  Only a DSI panel can use VP3: it has 8 bit output, a 200 MHz pixel clock
 *  at most and no HDMI PHY clock among its parents (Linux clk-rk3588.c
 *  dclk_vop3, rockchip_vop2_reg.c rk3588_vop_video_ports and
 *  rk3588_get_mipi_port_mux).
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef DISPLAY_PORT_MAP_H_
#define DISPLAY_PORT_MAP_H_

#include <RockchipDisplay.h>

#ifndef DPM_INLINE
#define DPM_INLINE  static inline
#endif

typedef unsigned int  dpm_u32;

#define DPM_PORTS  4u

/*
 * The layout number the OS reads from ACPI (\_SB.GPU0.DSP4, Gpu.asl): 0 is
 * one port.  A change of the table below needs a new number.
 */
#define DPM_LAYOUT_ONE_PORT    0u
#define DPM_LAYOUT_FOUR_PORTS  1u

#define DPM_MIPI  (VOP_OUTPUT_IF_MIPI0 | VOP_OUTPUT_IF_MIPI1)

DPM_INLINE dpm_u32
DpmPort (dpm_u32 Layout, dpm_u32 OutputIf)
{
  if (Layout != DPM_LAYOUT_FOUR_PORTS) {
    return 2;
  }

  if (OutputIf & VOP_OUTPUT_IF_HDMI0) {
    return 0;
  }

  if (OutputIf & (VOP_OUTPUT_IF_DP0 | VOP_OUTPUT_IF_DP1)) {
    return 1;
  }

  if (OutputIf & DPM_MIPI) {
    return 3;
  }

  return 2;
}

/*
 * The Esmart window, and the Cluster of the same number, of a port with
 * four ports.
 */
DPM_INLINE dpm_u32
DpmWindow (dpm_u32 Port)
{
  static const unsigned char  Window[DPM_PORTS] = { 0, 1, 3, 2 };

  return Window[Port & 3];
}

/*
 * OVL_LAYER_SEL with four ports: two layers per port, from VP0 up, the
 * Esmart below the (unused) Cluster.  Window IDs: Cluster0..3 are 0, 1, 4, 5
 * and Esmart0..3 are 2, 3, 6, 7.
 */
DPM_INLINE dpm_u32
DpmLayerSel (void)
{
  static const unsigned char  Cluster[4] = { 0, 1, 4, 5 };
  static const unsigned char  Esmart[4]  = { 2, 3, 6, 7 };
  dpm_u32                     Port;
  dpm_u32                     Val = 0;

  for (Port = 0; Port < DPM_PORTS; Port++) {
    Val |= (dpm_u32)Esmart[DpmWindow (Port)] << (Port * 8);
    Val |= (dpm_u32)Cluster[DpmWindow (Port)] << (Port * 8 + 4);
  }

  return Val;
}

/*
 * OVL_PORT_SEL with four ports: [15:0] the number of the last layer of each
 * port, [23:16] the port of Cluster0..3, [31:24] the port of Esmart0..3.
 */
DPM_INLINE dpm_u32
DpmPortSel (void)
{
  dpm_u32  Port;
  dpm_u32  Val = 0;

  for (Port = 0; Port < DPM_PORTS; Port++) {
    Val |= (Port * 2 + 1) << (Port * 4);
    Val |= Port << (16 + DpmWindow (Port) * 2);
    Val |= Port << (24 + DpmWindow (Port) * 2);
  }

  return Val;
}

/* Background delay of a port, Linux rk3588_vop_video_ports pre_scan_max_dly[3]. */
DPM_INLINE dpm_u32
DpmBgDelay (dpm_u32 Port)
{
  return (Port < 2) ? 54 : 52;
}

/*
 * Whether another connector may be lit with the primary display's timing.
 * With one port that is up to the user ("Duplicate Primary Display").  With
 * four ports a panel's timing is never sent to a monitor, nor a monitor's
 * to a panel.
 */
DPM_INLINE int
DpmMayCopy (dpm_u32 Layout, dpm_u32 PrimaryIf, dpm_u32 OutputIf)
{
  if (Layout != DPM_LAYOUT_FOUR_PORTS) {
    return 1;
  }

  return ((PrimaryIf & DPM_MIPI) != 0) == ((OutputIf & DPM_MIPI) != 0);
}

/*
 * A pixel clock from V0PLL: the PLL runs at Rate times the divider, at
 * least 600 MHz as with one port (Rk3588CruLib DCLK_VOP2_SRC).  0: the
 * divider does not fit in its field (MaxDiv).
 */
#define DPM_V0PLL_MIN  600000000u

DPM_INLINE dpm_u32
DpmV0pllDiv (dpm_u32 Rate, dpm_u32 MaxDiv)
{
  dpm_u32  Div;

  if (Rate == 0) {
    return 0;
  }

  Div = (DPM_V0PLL_MIN + Rate - 1) / Rate;
  return (Div <= MaxDiv) ? Div : 0;
}

/*
 * Clock registers, all with a write mask in the high half (clk-rk3588.c).
 * DCLK_VOP0..2: CLKSEL_CON(112) from bit 7, two bits each: 0 the port's own
 * dclk_vopN_src, 1 the HDMI0 PHY, 2 the HDMI1 PHY.
 */
DPM_INLINE dpm_u32
DpmClksel112 (dpm_u32 Port, dpm_u32 Parent)
{
  dpm_u32  Shift = 7 + Port * 2;

  return (3u << (Shift + 16)) | (Parent << Shift);
}

/* dclk_vop1_src: CLKSEL_CON(111) mux [15:14], divider [13:9]; 2 is V0PLL. */
#define DPM_VOP1_SRC_MAX_DIV  32u
DPM_INLINE dpm_u32
DpmClksel111Vop1 (dpm_u32 Div)
{
  return 0xFE000000u | (2u << 14) | ((Div - 1) << 9);
}

/* DCLK_VOP3: CLKSEL_CON(113) mux [8:7], divider [6:0]; 2 is V0PLL. */
#define DPM_VOP3_MAX_DIV  128u
DPM_INLINE dpm_u32
DpmClksel113 (dpm_u32 Div)
{
  return 0x01FF0000u | (2u << 7) | (Div - 1);
}

/*
 * What an OS driver expects to find running for all four outputs, open and
 * out of reset after a cold start and nowhere closed by the firmware:
 * CLKGATE_CON and SOFTRST_CON numbers and bits.  The HDMI PHYs' INIT, CMN and
 * LANE resets and the USBDP PHY are not here: their drivers sequence them.
 */
typedef struct {
  unsigned short    Con;
  unsigned short    Bits;
} DPM_CON_BITS;

#define DPM_GATES  {                                                          \
    { 52, 0x3F0F },  /* VOP roots, hclk, aclk, dclk_vop0..2_src, dclk_vop0 */ \
    { 53, 0x01F7 },  /* dclk_vop1..3, both DSI hosts, clk_vop_pmu */          \
    { 55, 0x042B },  /* VO0 roots, hclk_vo0, pclk_vo0grf */                   \
    { 56, 0x0114 },  /* clk_aux16m_0, pclk_dp0, clk_dp0 */                    \
    { 59, 0x1215 },  /* VO1 roots, hclk_vo1, pclk_vo1grf */                   \
    { 60, 0x0800 },  /* pclk_hdmitx0 */                                       \
    { 61, 0x0085 },  /* clk_hdmitx0_ref, pclk_hdmitx1, clk_hdmitx1_ref */     \
    { 72, 0x0060 },  /* pclk_hdptx0, pclk_hdptx1 */                           \
    { 73, 0x3000 },  /* clk_hdmihdp0, clk_hdmihdp1 */                         \
}

#define DPM_RESETS  {                                                         \
    { 52, 0x2300 },  /* h_vop, a_vop, d_vop0 */                               \
    { 53, 0x0007 },  /* d_vop1..3 */                                          \
    { 56, 0x0100 },  /* dp0 */                                                \
    { 60, 0x0800 },  /* p_hdmitx0 */                                          \
    { 61, 0x0085 },  /* hdmitx0_ref, p_hdmitx1, hdmitx1_ref */                \
    { 64, 0x3000 },  /* linksym_hdmitxphy0, linksym_hdmitxphy1 */             \
    { 72, 0x0060 },  /* p_hdptx0, p_hdptx1 */                                 \
    { 73, 0x3000 },  /* hdmihdp0, hdmihdp1 */                                 \
}

/* PMU repair status bits of PD_VOP, PD_VO0 and PD_VO1: 1 is on. */
#define DPM_PMU_REPAIR_STATUS  0xFD8D8290u
#define DPM_PD_BITS            0x00070000u

#define DPM_VOP_OVL_PORT_SEL   0xFDD90608u

#endif
