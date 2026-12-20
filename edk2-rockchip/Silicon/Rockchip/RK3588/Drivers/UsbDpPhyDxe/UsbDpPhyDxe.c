/** @file
 *
 *  Rockchip USBDP Combo PHY with Samsung IP block driver
 *
 *  This was ported from U-Boot upstream/downstream. The lane orientation
 *  and DisplayPort pin assignment of a USB-C port come from UsbcDp.c when
 *  the board has one (UsbcPortLib); otherwise the fixed PcdDpNLaneMux.
 *
 *  After all features are merged in and tested, the code should ideally
 *  be refactored to meet EDK II conventions.
 *
 *  U-Boot file: drivers/phy/rockchip/phy-rockchip-usbdp.c
 *
 *  Copyright (C) 2021 Rockchip Electronics Co., Ltd
 *  Copyright (c) 2023, Mario Bălănică <mariobalanica02@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  This code can be relicensed as BSD-2-Clause-Patent if permission
 *  is granted by the original authors.
 *
 **/

#include <Protocol/DpPhy.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/RockchipPlatformLib.h>
#include <VarStoreData.h>
#include <Soc.h>

#include "uboot-env.h"

#include "UsbDpPhy.h"
#include "UsbcDp.h"

#define BIT_WRITEABLE_SHIFT	16

enum {
	DP_BW_RBR,
	DP_BW_HBR,
	DP_BW_HBR2,
	DP_BW_HBR3,
};

enum {
	UDPHY_MODE_NONE		= 0,
	UDPHY_MODE_USB		= BIT(0),
	UDPHY_MODE_DP		= BIT(1),
	UDPHY_MODE_DP_USB	= BIT(1) | BIT(0),
};

struct udphy_grf_reg {
	unsigned int	offset;
	unsigned int	bitend;
	unsigned int	bitstart;
	unsigned int	disable;
	unsigned int	enable;
};

/**
 * struct reg_sequence - An individual write from a sequence of writes.
 *
 * @reg: Register address.
 * @def: Register value.
 * @delay_us: Delay to be applied after the register write in microseconds
 *
 * Register/value pairs for sequences of writes with an optional delay in
 * microseconds to be applied after each write.
 */
struct reg_sequence {
	unsigned int reg;
	unsigned int def;
	unsigned int delay_us;
};

struct udphy_grf_cfg {
	/* u2phy-grf */
	struct udphy_grf_reg	bvalid_phy_con;
	struct udphy_grf_reg	bvalid_grf_con;

	/* usb-grf */
	struct udphy_grf_reg	usb3otg0_cfg;
	struct udphy_grf_reg	usb3otg1_cfg;

	/* usbdpphy-grf */
	struct udphy_grf_reg	low_pwrn;
	struct udphy_grf_reg	rx_lfps;
};

struct dp_tx_drv_ctrl {
	u32 trsv_reg0204;
	u32 trsv_reg0205;
	u32 trsv_reg0206;
	u32 trsv_reg0207;
};

struct rockchip_udphy;

struct rockchip_udphy_cfg {
	struct udphy_grf_cfg grfcfg;
	const struct dp_tx_drv_ctrl (*dp_tx_ctrl_cfg[4])[4];
	int (*combophy_init)(struct rockchip_udphy *udphy);
	int (*dp_phy_set_rate)(struct rockchip_udphy *udphy,
			       DP_PHY_CONFIGURATION *dp);
	int (*dp_phy_set_voltages)(struct rockchip_udphy *udphy,
				   DP_PHY_CONFIGURATION *dp);
	int (*dplane_enable)(struct rockchip_udphy *udphy, int dp_lanes);
	int (*dplane_select)(struct rockchip_udphy *udphy);
};

struct cru_reset_reg {
	unsigned int	offset;
	unsigned int	bit;
};

struct rockchip_udphy {
	UINT32 Signature;
	EFI_HANDLE Handle;
	DP_PHY_PROTOCOL DpPhyProtocol;

	UINTN pma_regmap;
	UINTN u2phygrf;
	UINTN udphygrf;
	UINTN usbgrf;
	UINTN vogrf;

	/* clocks and rests */
	struct cru_reset_reg rst_init;
	struct cru_reset_reg rst_cmn;
	struct cru_reset_reg rst_lane;
	struct cru_reset_reg rst_pcs_apb;
	struct cru_reset_reg rst_pma_apb;

	/* PHY status management */
	bool flip;
	bool mode_change;
	u8 mode;
	u8 status;

	/* utilized for USB */
	bool hs; /* flag for high-speed */

	/* utilized for DP */
	//struct gpio_desc *sbu1_dc_gpio;
	//struct gpio_desc *sbu2_dc_gpio;
	u32 lane_mux_sel[4];
	u32 dp_lane_sel[4];
	u32 dp_aux_dout_sel;
	u32 dp_aux_din_sel;
	u32 max_link_rate;
	u8 bw; /* dp bandwidth */
	int id;

	/* PHY const config */
	const struct rockchip_udphy_cfg *cfgs;
};

#define UDPHY_SIGNATURE          SIGNATURE_32 ('U', 'D', 'P', 'Y')

#define ROCKCHIP_UDPHY_FROM_DP_PHY_PROTOCOL(a) CR (a, struct rockchip_udphy, DpPhyProtocol, UDPHY_SIGNATURE)

static const struct dp_tx_drv_ctrl rk3588_dp_tx_drv_ctrl_rbr_hbr[4][4] = {
	/* voltage swing 0, pre-emphasis 0->3 */
	{
		{ 0x20, 0x10, 0x42, 0xe5 },
		{ 0x26, 0x14, 0x42, 0xe5 },
		{ 0x29, 0x18, 0x42, 0xe5 },
		{ 0x2b, 0x1c, 0x43, 0xe7 },
	},

	/* voltage swing 1, pre-emphasis 0->2 */
	{
		{ 0x23, 0x10, 0x42, 0xe7 },
		{ 0x2a, 0x17, 0x43, 0xe7 },
		{ 0x2b, 0x1a, 0x43, 0xe7 },
	},

	/* voltage swing 2, pre-emphasis 0->1 */
	{
		{ 0x27, 0x10, 0x42, 0xe7 },
		{ 0x2b, 0x17, 0x43, 0xe7 },
	},

	/* voltage swing 3, pre-emphasis 0 */
	{
		{ 0x29, 0x10, 0x43, 0xe7 },
	},
};

static const struct dp_tx_drv_ctrl rk3588_dp_tx_drv_ctrl_hbr2[4][4] = {
	/* voltage swing 0, pre-emphasis 0->3 */
	{
		{ 0x21, 0x10, 0x42, 0xe5 },
		{ 0x26, 0x14, 0x42, 0xe5 },
		{ 0x26, 0x16, 0x43, 0xe5 },
		{ 0x2a, 0x19, 0x43, 0xe7 },
	},

	/* voltage swing 1, pre-emphasis 0->2 */
	{
		{ 0x24, 0x10, 0x42, 0xe7 },
		{ 0x2a, 0x17, 0x43, 0xe7 },
		{ 0x2b, 0x1a, 0x43, 0xe7 },
	},

	/* voltage swing 2, pre-emphasis 0->1 */
	{
		{ 0x28, 0x10, 0x42, 0xe7 },
		{ 0x2b, 0x17, 0x43, 0xe7 },
	},

	/* voltage swing 3, pre-emphasis 0 */
	{
		{ 0x28, 0x10, 0x43, 0xe7 },
	},
};

static const struct dp_tx_drv_ctrl rk3588_dp_tx_drv_ctrl_hbr3[4][4] = {
	/* voltage swing 0, pre-emphasis 0->3 */
	{
		{ 0x21, 0x10, 0x42, 0xe5 },
		{ 0x26, 0x14, 0x42, 0xe5 },
		{ 0x26, 0x16, 0x43, 0xe5 },
		{ 0x29, 0x18, 0x43, 0xe7 },
	},

	/* voltage swing 1, pre-emphasis 0->2 */
	{
		{ 0x24, 0x10, 0x42, 0xe7 },
		{ 0x2a, 0x18, 0x43, 0xe7 },
		{ 0x2b, 0x1b, 0x43, 0xe7 }
	},

	/* voltage swing 2, pre-emphasis 0->1 */
	{
		{ 0x27, 0x10, 0x42, 0xe7 },
		{ 0x2b, 0x18, 0x43, 0xe7 }
	},

	/* voltage swing 3, pre-emphasis 0 */
	{
		{ 0x28, 0x10, 0x43, 0xe7 },
	},
};

static const struct reg_sequence rk3588_udphy_24m_refclk_cfg[] = {
	{0x0090, 0x68}, {0x0094, 0x68},
	{0x0128, 0x24}, {0x012c, 0x44},
	{0x0130, 0x3f}, {0x0134, 0x44},
	{0x015c, 0xa9}, {0x0160, 0x71},
	{0x0164, 0x71}, {0x0168, 0xa9},
	{0x0174, 0xa9}, {0x0178, 0x71},
	{0x017c, 0x71}, {0x0180, 0xa9},
	{0x018c, 0x41}, {0x0190, 0x00},
	{0x0194, 0x05}, {0x01ac, 0x2a},
	{0x01b0, 0x17}, {0x01b4, 0x17},
	{0x01b8, 0x2a}, {0x01c8, 0x04},
	{0x01cc, 0x08}, {0x01d0, 0x08},
	{0x01d4, 0x04}, {0x01d8, 0x20},
	{0x01dc, 0x01}, {0x01e0, 0x09},
	{0x01e4, 0x03}, {0x01f0, 0x29},
	{0x01f4, 0x02}, {0x01f8, 0x02},
	{0x01fc, 0x29}, {0x0208, 0x2a},
	{0x020c, 0x17}, {0x0210, 0x17},
	{0x0214, 0x2a}, {0x0224, 0x20},
	{0x03f0, 0x0d}, {0x03f4, 0x09},
	{0x03f8, 0x09}, {0x03fc, 0x0d},
	{0x0404, 0x0e}, {0x0408, 0x14},
	{0x040c, 0x14}, {0x0410, 0x3b},
	{0x0ce0, 0x68}, {0x0ce8, 0xd0},
	{0x0cf0, 0x87}, {0x0cf8, 0x70},
	{0x0d00, 0x70}, {0x0d08, 0xa9},
	{0x1ce0, 0x68}, {0x1ce8, 0xd0},
	{0x1cf0, 0x87}, {0x1cf8, 0x70},
	{0x1d00, 0x70}, {0x1d08, 0xa9},
	{0x0a3c, 0xd0}, {0x0a44, 0xd0},
	{0x0a48, 0x01}, {0x0a4c, 0x0d},
	{0x0a54, 0xe0}, {0x0a5c, 0xe0},
	{0x0a64, 0xa8}, {0x1a3c, 0xd0},
	{0x1a44, 0xd0}, {0x1a48, 0x01},
	{0x1a4c, 0x0d}, {0x1a54, 0xe0},
	{0x1a5c, 0xe0}, {0x1a64, 0xa8}
};

static const struct reg_sequence rk3588_udphy_init_sequence[] = {
	{0x0104, 0x44}, {0x0234, 0xE8},
	{0x0248, 0x44}, {0x028C, 0x18},
	{0x081C, 0xE5}, {0x0878, 0x00},
	{0x0994, 0x1C}, {0x0AF0, 0x00},
	{0x181C, 0xE5}, {0x1878, 0x00},
	{0x1994, 0x1C}, {0x1AF0, 0x00},
	{0x0428, 0x60}, {0x0D58, 0x33},
	{0x1D58, 0x33}, {0x0990, 0x74},
	{0x0D64, 0x17}, {0x08C8, 0x13},
	{0x1990, 0x74}, {0x1D64, 0x17},
	{0x18C8, 0x13}, {0x0D90, 0x40},
	{0x0DA8, 0x40}, {0x0DC0, 0x40},
	{0x0DD8, 0x40}, {0x1D90, 0x40},
	{0x1DA8, 0x40}, {0x1DC0, 0x40},
	{0x1DD8, 0x40}, {0x03C0, 0x30},
	{0x03C4, 0x06}, {0x0E10, 0x00},
	{0x1E10, 0x00}, {0x043C, 0x0F},
	{0x0D2C, 0xFF}, {0x1D2C, 0xFF},
	{0x0D34, 0x0F}, {0x1D34, 0x0F},
	{0x08FC, 0x2A}, {0x0914, 0x28},
	{0x0A30, 0x03}, {0x0E38, 0x05},
	{0x0ECC, 0x27}, {0x0ED0, 0x22},
	{0x0ED4, 0x26}, {0x18FC, 0x2A},
	{0x1914, 0x28}, {0x1A30, 0x03},
	{0x1E38, 0x05}, {0x1ECC, 0x27},
	{0x1ED0, 0x22}, {0x1ED4, 0x26},
	{0x0048, 0x0F}, {0x0060, 0x3C},
	{0x0064, 0xF7}, {0x006C, 0x20},
	{0x0070, 0x7D}, {0x0074, 0x68},
	{0x0AF4, 0x1A}, {0x1AF4, 0x1A},
	{0x0440, 0x3F}, {0x10D4, 0x08},
	{0x20D4, 0x08}, {0x00D4, 0x30},
	{0x0024, 0x6e},
};

static inline int grfreg_write(UINTN base,
			       const struct udphy_grf_reg *reg, bool en)
{
	u32 val, mask, tmp;

	tmp = en ? reg->enable : reg->disable;
	mask = GENMASK(reg->bitend, reg->bitstart);
	val = (tmp << reg->bitstart) | (mask << BIT_WRITEABLE_SHIFT);

	return regmap_write(base, reg->offset, val);
}

static int __regmap_multi_reg_write(UINTN map,
				    const struct reg_sequence *regs,
				    int num_regs)
{
	int i, ret = 0;

	for (i = 0; i < num_regs; i++) {
		ret = regmap_write(map, regs[i].reg, regs[i].def);

		if (regs[i].delay_us)
			udelay(regs[i].delay_us);
	}

	return ret;
}

static int udphy_clk_init(struct rockchip_udphy *udphy)
{
	return 0;
}

static int udphy_reset(struct cru_reset_reg *reset, BOOLEAN assert)
{
	struct udphy_grf_reg grf;
	grf.offset = reset->offset;
	grf.bitend = reset->bit;
	grf.bitstart = reset->bit;
	grf.disable = 0;
	grf.enable = 1;

	return grfreg_write(CRU_BASE, &grf, assert);
}

static int udphy_reset_assert(struct cru_reset_reg *reset)
{
	return udphy_reset(reset, TRUE);
}

static int udphy_reset_deassert(struct cru_reset_reg *reset)
{
	return udphy_reset(reset, FALSE);
}

/*
 * The PMA registers (pma_regmap) sit behind the PHY's APB, and an access to
 * them while rst_pma_apb is asserted never completes: the CPU stalls on the
 * bus and the boot hangs without a word.  The PHY is held there after
 * udphy_reset_init() until udphy_setup() runs, which for a DP-only (4-lane)
 * or USB3-disabled PHY is the first DP power-on, and again after
 * udphy_disable().  The CRU soft reset register is always readable.
 */
static bool udphy_pma_accessible(struct rockchip_udphy *udphy)
{
	return (MmioRead32 (CRU_BASE + udphy->rst_pma_apb.offset) &
		BIT(udphy->rst_pma_apb.bit)) == 0;
}

static int udphy_reset_init(struct rockchip_udphy *udphy)
{
	udphy_reset_assert (&udphy->rst_init);
	udphy_reset_assert (&udphy->rst_cmn);
	udphy_reset_assert (&udphy->rst_lane);
	udphy_reset_assert (&udphy->rst_pcs_apb);
	udphy_reset_assert (&udphy->rst_pma_apb);

	return 0;
}

static void udphy_u3_port_disable(struct rockchip_udphy *udphy, u8 disable)
{
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;
	const struct udphy_grf_reg *preg;

	preg = udphy->id ? &cfg->grfcfg.usb3otg1_cfg : &cfg->grfcfg.usb3otg0_cfg;
	grfreg_write(udphy->usbgrf, preg, disable);
}

__maybe_unused
static void udphy_usb_bvalid_enable(struct rockchip_udphy *udphy, u8 enable)
{
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;

	grfreg_write(udphy->u2phygrf, &cfg->grfcfg.bvalid_phy_con, enable);
	grfreg_write(udphy->u2phygrf, &cfg->grfcfg.bvalid_grf_con, enable);
}

/*
 * In usb/dp combo phy driver, here are 2 ways to mapping lanes.
 *
 * 1 Type-C Mapping table (DP_Alt_Mode V1.0b remove ABF pin mapping)
 * ---------------------------------------------------------------------------
 * Type-C Pin   B11-B10       A2-A3       A11-A10       B2-B3
 * PHY Pad      ln0(tx/rx)    ln1(tx)     ln2(tx/rx)    ln3(tx)
 * C/E(Normal)  dpln3         dpln2       dpln0         dpln1
 * C/E(Flip  )  dpln0         dpln1       dpln3         dpln2
 * D/F(Normal)  usbrx         usbtx       dpln0         dpln1
 * D/F(Flip  )  dpln0         dpln1       usbrx         usbtx
 * A(Normal  )  dpln3         dpln1       dpln2         dpln0
 * A(Flip    )  dpln2         dpln0       dpln3         dpln1
 * B(Normal  )  usbrx         usbtx       dpln1         dpln0
 * B(Flip    )  dpln1         dpln0       usbrx         usbtx
 * ---------------------------------------------------------------------------
 *
 * 2 Mapping the lanes in dtsi
 * if all 4 lane assignment for dp function, define rockchip,dp-lane-mux = <x x x x>;
 * sample as follow:
 * ---------------------------------------------------------------------------
 *                        B11-B10       A2-A3       A11-A10       B2-B3
 * rockchip,dp-lane-mux   ln0(tx/rx)    ln1(tx)     ln2(tx/rx)    ln3(tx)
 * <0 1 2 3>              dpln0         dpln1       dpln2         dpln3
 * <2 3 0 1>              dpln2         dpln3       dpln0         dpln1
 * ---------------------------------------------------------------------------
 * if 2 lane for dp function, 2 lane for usb function, define rockchip,dp-lane-mux = <x x>;
 * sample as follow:
 * ---------------------------------------------------------------------------
 *                        B11-B10       A2-A3       A11-A10       B2-B3
 * rockchip,dp-lane-mux   ln0(tx/rx)    ln1(tx)     ln2(tx/rx)    ln3(tx)
 * <0 1>                  dpln0         dpln1       usbrx         usbtx
 * <2 3>                  usbrx         usbtx       dpln0         dpln1
 * ---------------------------------------------------------------------------
 */
static int udphy_dplane_select(struct rockchip_udphy *udphy)
{
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;

	if (cfg->dplane_select)
		return cfg->dplane_select(udphy);

	return 0;
}

static int udphy_dplane_get(struct rockchip_udphy *udphy)
{
	int dp_lanes;

	switch (udphy->mode) {
	case UDPHY_MODE_DP:
		dp_lanes = 4;
		break;
	case UDPHY_MODE_DP_USB:
		dp_lanes = 2;
		break;
	case UDPHY_MODE_USB:
		/* fallthrough; */
	default:
		dp_lanes = 0;
		break;
	}

	return dp_lanes;
}

static int udphy_dplane_enable(struct rockchip_udphy *udphy, int dp_lanes)
{
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;
	int ret = 0;

	if (cfg->dplane_enable)
		ret = cfg->dplane_enable(udphy, dp_lanes);

	return ret;
}

__maybe_unused
static int upphy_set_typec_default_mapping(struct rockchip_udphy *udphy)
{
	if (udphy->flip) {
		udphy->dp_lane_sel[0] = 0;
		udphy->dp_lane_sel[1] = 1;
		udphy->dp_lane_sel[2] = 3;
		udphy->dp_lane_sel[3] = 2;
		udphy->lane_mux_sel[0] = PHY_LANE_MUX_DP;
		udphy->lane_mux_sel[1] = PHY_LANE_MUX_DP;
		udphy->lane_mux_sel[2] = PHY_LANE_MUX_USB;
		udphy->lane_mux_sel[3] = PHY_LANE_MUX_USB;
		udphy->dp_aux_dout_sel = PHY_AUX_DP_DATA_POL_INVERT;
		udphy->dp_aux_din_sel = PHY_AUX_DP_DATA_POL_INVERT;
	} else {
		udphy->dp_lane_sel[0] = 2;
		udphy->dp_lane_sel[1] = 3;
		udphy->dp_lane_sel[2] = 1;
		udphy->dp_lane_sel[3] = 0;
		udphy->lane_mux_sel[0] = PHY_LANE_MUX_USB;
		udphy->lane_mux_sel[1] = PHY_LANE_MUX_USB;
		udphy->lane_mux_sel[2] = PHY_LANE_MUX_DP;
		udphy->lane_mux_sel[3] = PHY_LANE_MUX_DP;
		udphy->dp_aux_dout_sel = PHY_AUX_DP_DATA_POL_NORMAL;
		udphy->dp_aux_din_sel = PHY_AUX_DP_DATA_POL_NORMAL;
	}

	udphy->mode = UDPHY_MODE_DP_USB;

	return 0;
}

static int udphy_setup(struct rockchip_udphy *udphy)
{
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;
	int ret = 0;

	if (cfg->combophy_init) {
		ret = cfg->combophy_init(udphy);
		if (ret)
			dev_err(udphy->dev, "failed to init usbdp combophy\n");
	}

	return ret;
}

static int udphy_disable(struct rockchip_udphy *udphy)
{
	udphy_reset_assert (&udphy->rst_init);
	udphy_reset_assert (&udphy->rst_cmn);
	udphy_reset_assert (&udphy->rst_lane);
	udphy_reset_assert (&udphy->rst_pcs_apb);
	udphy_reset_assert (&udphy->rst_pma_apb);

	return 0;
}

static int udphy_parse_lane_mux_data(struct rockchip_udphy *udphy, UINT8 *prop, UINTN num_lanes)
{
	int i;

	if (!prop) {
		dev_dbg(udphy->dev,
			"failed to find dp lane mux, following dp alt mode\n");
		udphy->mode = UDPHY_MODE_USB;
		return 0;
	}

	if (num_lanes != 2 && num_lanes != 4) {
		dev_err(udphy->dev, "invalid number of lane mux\n");
		return -EINVAL;
	}

	for (i = 0; i < num_lanes; i++) {
		udphy->dp_lane_sel[i] = prop[i];
	}

	for (i = 0; i < num_lanes; i++) {
		int j;

		if (udphy->dp_lane_sel[i] > 3) {
			dev_err(udphy->dev,
				"lane mux between 0 and 3, exceeding the range\n");
			return -EINVAL;
		}

		udphy->lane_mux_sel[udphy->dp_lane_sel[i]] = PHY_LANE_MUX_DP;

		for (j = i + 1; j < num_lanes; j++) {
			if (udphy->dp_lane_sel[i] == udphy->dp_lane_sel[j]) {
				dev_err(udphy->dev,
					"set repeat lane mux value\n");
				return -EINVAL;
			}
		}
	}

	udphy->mode = UDPHY_MODE_DP;
	if (num_lanes == 2) {
		udphy->mode |= UDPHY_MODE_USB;
		udphy->flip = udphy->lane_mux_sel[0] == PHY_LANE_MUX_DP ? true : false;
	}

	return 0;
}

static int udphy_power_on(struct rockchip_udphy *udphy, u8 mode)
{
	int ret;

	if (!(udphy->mode & mode)) {
		dev_info(udphy->dev, "mode 0x%02x is not support\n", mode);
		return 0;
	}

	if (udphy->status == UDPHY_MODE_NONE) {
		udphy->mode_change = false;
		ret = udphy_setup(udphy);
		if (ret)
			return ret;

		if (udphy->mode & UDPHY_MODE_USB)
			udphy_u3_port_disable(udphy, false);
	} else if (udphy->mode_change) {
		udphy->mode_change = false;
		udphy->status = UDPHY_MODE_NONE;
		if (udphy->mode == UDPHY_MODE_DP)
			udphy_u3_port_disable(udphy, true);

		ret = udphy_disable(udphy);
		if (ret)
			return ret;
		ret = udphy_setup(udphy);
		if (ret)
			return ret;
	}

	udphy->status |= mode;

	return 0;
}

static int udphy_power_off(struct rockchip_udphy *udphy, u8 mode)
{
	int ret;

	if (!(udphy->mode & mode)) {
		dev_info(udphy->dev, "mode 0x%02x is not supported\n", mode);
		return 0;
	}

	if (!udphy->status)
		return 0;

	udphy->status &= ~mode;

	if (udphy->status == UDPHY_MODE_NONE) {
		ret = udphy_disable(udphy);
		if (ret)
			return ret;
	}

	return 0;
}

static int rockchip_dpphy_power_on(struct rockchip_udphy *udphy)
{
	int ret, dp_lanes;

	dp_lanes = udphy_dplane_get(udphy);
	udphy->DpPhyProtocol.Capabilities.BusWidth = dp_lanes;
	udphy->DpPhyProtocol.Capabilities.MaximumLinkRate = udphy->max_link_rate;

	ret = udphy_power_on(udphy, UDPHY_MODE_DP);
	if (ret)
		return ret;

	ret = udphy_dplane_enable(udphy, dp_lanes);
	if (ret)
		return ret;

	return udphy_dplane_select(udphy);
}

static int rockchip_dpphy_power_off(struct rockchip_udphy *udphy)
{
	int ret;

	/* Never powered, or already off: the PMA may be held in reset. */
	if (!(udphy->status & UDPHY_MODE_DP) || !udphy_pma_accessible(udphy))
		return udphy_power_off(udphy, UDPHY_MODE_DP);

	ret = udphy_dplane_enable(udphy, 0);
	if (ret)
		return ret;

	return udphy_power_off(udphy, UDPHY_MODE_DP);
}

static int rockchip_dpphy_verify_config(struct rockchip_udphy *udphy,
					DP_PHY_CONFIGURATION *dp)
{
	int i;

	/* If changing link rate was required, verify it's supported. */
	if (dp->SetLinkRateAndSpreadSpectrum) {
		switch (dp->LinkRate) {
		case 1620:
		case 2700:
		case 5400:
		case 8100:
			/* valid bit rate */
			break;
		default:
			return -EINVAL;
		}
	}

	/* Verify lane count. */
	switch (dp->LaneCount) {
	case 1:
	case 2:
	case 4:
		/* valid lane count. */
		break;
	default:
		return -EINVAL;
	}

	/*
	 * If changing voltages is required, check swing and pre-emphasis
	 * levels, per-lane.
	 */
	if (dp->SetVoltageSwingAndPreEmphasisLevels) {
		/* Lane count verified previously. */
		for (i = 0; i < dp->LaneCount; i++) {
			if (dp->LaneVoltageSwingLevels[i] > 3 || dp->LanePreEmphasisLevels[i] > 3)
				return -EINVAL;

			/*
			 * Sum of voltage swing and pre-emphasis levels cannot
			 * exceed 3.
			 */
			if (dp->LaneVoltageSwingLevels[i] + dp->LanePreEmphasisLevels[i] > 3)
				return -EINVAL;
		}
	}

	return 0;
}

static int rockchip_dpphy_configure(struct rockchip_udphy *udphy,
				    DP_PHY_CONFIGURATION *dp)
{
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;
	int ret;

	ret = rockchip_dpphy_verify_config(udphy, dp);
	if (ret)
		return ret;

	if (!udphy_pma_accessible(udphy)) {
		DEBUG ((DEBUG_ERROR, "UsbDpPhy%u: DP configure with the PMA held in reset (DP not powered), refused\n",
			udphy->id));
		return -EIO;
	}

	if (dp->SetLinkRateAndSpreadSpectrum && cfg->dp_phy_set_rate) {
		ret = cfg->dp_phy_set_rate(udphy, dp);
		if (ret) {
			dev_err(udphy->dev, "rockchip_hdptx_phy_set_rate failed\n");
			return ret;
		}
	}

	if (dp->SetVoltageSwingAndPreEmphasisLevels && cfg->dp_phy_set_voltages) {
		ret = cfg->dp_phy_set_voltages(udphy, dp);
		if (ret) {
			dev_err(udphy->dev, "rockchip_dp_phy_set_voltages failed\n");
			return ret;
		}
	}

	return 0;
}

static int rockchip_u3phy_init(struct rockchip_udphy *udphy)
{
	/* DP only or high-speed, disable U3 port */
	if (!(udphy->mode & UDPHY_MODE_USB) || udphy->hs) {
		udphy_u3_port_disable(udphy, true);
		return 0;
	}

	return udphy_power_on(udphy, UDPHY_MODE_USB);
}

static int rockchip_u3phy_exit(struct rockchip_udphy *udphy)
{
	/* DP only or high-speed */
	if (!(udphy->mode & UDPHY_MODE_USB) || udphy->hs)
		return 0;

	return udphy_power_off(udphy, UDPHY_MODE_USB);
}

static int rk3588_udphy_refclk_set(struct rockchip_udphy *udphy)
{
	/* configure phy reference clock */
	return __regmap_multi_reg_write(udphy->pma_regmap,
					rk3588_udphy_24m_refclk_cfg,
					ARRAY_SIZE(rk3588_udphy_24m_refclk_cfg));
}

static int rk3588_udphy_status_check(struct rockchip_udphy *udphy)
{
	unsigned int val;
	int ret;

	if (!(udphy->mode & UDPHY_MODE_USB))
		return 0;

	/* LCPLL check */
	ret = regmap_read_poll_timeout(udphy->pma_regmap,
				       CMN_ANA_LCPLL_DONE_OFFSET,
				       val, (val & CMN_ANA_LCPLL_AFC_DONE) &&
				       (val & CMN_ANA_LCPLL_LOCK_DONE),
				       200, 100);
	if (ret) {
		dev_err(udphy->dev, "cmn ana lcpll lock timeout\n");
		return ret;
	}

	if (!udphy->flip) {
		ret = regmap_read_poll_timeout(udphy->pma_regmap,
					       TRSV_LN0_MON_RX_CDR_DONE_OFFSET,
					       val,
					       val & TRSV_LN0_MON_RX_CDR_LOCK_DONE,
					       200, 100);
		if (ret)
			dev_err(udphy->dev, "trsv ln0 mon rx cdr lock timeout\n");
	} else {
		ret = regmap_read_poll_timeout(udphy->pma_regmap,
					       TRSV_LN2_MON_RX_CDR_DONE_OFFSET,
					       val,
					       val & TRSV_LN2_MON_RX_CDR_LOCK_DONE,
					       200, 100);
		if (ret)
			dev_err(udphy->dev, "trsv ln2 mon rx cdr lock timeout\n");
	}

	return 0;
}

static int rk3588_udphy_init(struct rockchip_udphy *udphy)
{
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;
	int ret;

	/* enable rx lfps for usb */
	if (udphy->mode & UDPHY_MODE_USB)
		grfreg_write(udphy->udphygrf, &cfg->grfcfg.rx_lfps, true);

	/* Step 1: power on pma and deassert apb rstn */
	grfreg_write(udphy->udphygrf, &cfg->grfcfg.low_pwrn, true);

	udphy_reset_deassert(&udphy->rst_pma_apb);
	udphy_reset_deassert(&udphy->rst_pcs_apb);

	/* Step 2: set init sequence and phy refclk */
	ret = __regmap_multi_reg_write(udphy->pma_regmap,
				       rk3588_udphy_init_sequence,
				       ARRAY_SIZE(rk3588_udphy_init_sequence));
	if (ret) {
		dev_err(udphy->dev, "init sequence set error %d\n", ret);
		goto assert_apb;
	}

	ret = rk3588_udphy_refclk_set(udphy);
	if (ret) {
		dev_err(udphy->dev, "refclk set error %d\n", ret);
		goto assert_apb;
	}

	/* Step 3: configure lane mux */
	regmap_update_bits(udphy->pma_regmap, CMN_LANE_MUX_AND_EN_OFFSET,
			   CMN_DP_LANE_MUX_ALL | CMN_DP_LANE_EN_ALL,
			   FIELD_PREP(CMN_DP_LANE_MUX_N(3),
				      udphy->lane_mux_sel[3]) |
			   FIELD_PREP(CMN_DP_LANE_MUX_N(2),
				      udphy->lane_mux_sel[2]) |
			   FIELD_PREP(CMN_DP_LANE_MUX_N(1),
				      udphy->lane_mux_sel[1]) |
			   FIELD_PREP(CMN_DP_LANE_MUX_N(0),
				      udphy->lane_mux_sel[0]) |
			   FIELD_PREP(CMN_DP_LANE_EN_ALL, 0));

	/* Step 4: deassert init rstn and wait for 200ns from datasheet */
	if (udphy->mode & UDPHY_MODE_USB)
		udphy_reset_deassert(&udphy->rst_init);

	if (udphy->mode & UDPHY_MODE_DP) {
		regmap_update_bits(udphy->pma_regmap, CMN_DP_RSTN_OFFSET,
				   CMN_DP_INIT_RSTN,
				   FIELD_PREP(CMN_DP_INIT_RSTN, 0x1));
	}

	udelay(1);

	/*  Step 5: deassert cmn/lane rstn */
	if (udphy->mode & UDPHY_MODE_USB) {
		udphy_reset_deassert(&udphy->rst_cmn);
		udphy_reset_deassert(&udphy->rst_lane);
	}

	/*  Step 6: wait for lock done of pll */
	ret = rk3588_udphy_status_check(udphy);
	if (ret)
		goto assert_phy;

	return 0;

assert_phy:
	udphy_reset_assert(&udphy->rst_init);
	udphy_reset_assert(&udphy->rst_cmn);
	udphy_reset_assert(&udphy->rst_lane);

assert_apb:
	udphy_reset_assert(&udphy->rst_pma_apb);
	udphy_reset_assert(&udphy->rst_pcs_apb);

	return ret;
}

static int rk3588_udphy_dplane_enable(struct rockchip_udphy *udphy, int dp_lanes)
{
	int i;
	u32 val = 0;

	for (i = 0; i < dp_lanes; i++)
		val |= BIT(udphy->dp_lane_sel[i]);

	regmap_update_bits(udphy->pma_regmap, CMN_LANE_MUX_AND_EN_OFFSET, CMN_DP_LANE_EN_ALL,
			   FIELD_PREP(CMN_DP_LANE_EN_ALL, val));

	if (!dp_lanes)
		regmap_update_bits(udphy->pma_regmap, CMN_DP_RSTN_OFFSET,
				   CMN_DP_CMN_RSTN, FIELD_PREP(CMN_DP_CMN_RSTN, 0x0));

	return 0;
}

static int rk3588_udphy_dplane_select(struct rockchip_udphy *udphy)
{
	u32 value = 0;

	switch (udphy->mode) {
	case UDPHY_MODE_DP:
		value |= 2 << udphy->dp_lane_sel[2] * 2;
		value |= 3 << udphy->dp_lane_sel[3] * 2;
	case UDPHY_MODE_DP_USB:
		value |= 0 << udphy->dp_lane_sel[0] * 2;
		value |= 1 << udphy->dp_lane_sel[1] * 2;
		break;
	case UDPHY_MODE_USB:
		break;
	default:
		break;
	}

	regmap_write(udphy->vogrf, udphy->id ? RK3588_GRF_VO0_CON2 : RK3588_GRF_VO0_CON0,
		     ((DP_AUX_DIN_SEL | DP_AUX_DOUT_SEL | DP_LANE_SEL_ALL) << 16) |
		     FIELD_PREP(DP_AUX_DIN_SEL, udphy->dp_aux_din_sel) |
		     FIELD_PREP(DP_AUX_DOUT_SEL, udphy->dp_aux_dout_sel) | value);

	return 0;
}

static int rk3588_dp_phy_set_rate(struct rockchip_udphy *udphy,
				  DP_PHY_CONFIGURATION *dp)
{
	u32 val;
	int ret;

	regmap_update_bits(udphy->pma_regmap, CMN_DP_RSTN_OFFSET,
			   CMN_DP_CMN_RSTN, FIELD_PREP(CMN_DP_CMN_RSTN, 0x0));

	switch (dp->LinkRate) {
	case 1620:
		udphy->bw = DP_BW_RBR;
		break;
	case 2700:
		udphy->bw = DP_BW_HBR;
		break;
	case 5400:
		udphy->bw = DP_BW_HBR2;
		break;
	case 8100:
		udphy->bw = DP_BW_HBR3;
		break;
	default:
		return -EINVAL;
	}

	regmap_update_bits(udphy->pma_regmap, CMN_DP_LINK_OFFSET, CMN_DP_TX_LINK_BW,
			   FIELD_PREP(CMN_DP_TX_LINK_BW, udphy->bw));
	regmap_update_bits(udphy->pma_regmap, CMN_SSC_EN_OFFSET, CMN_ROPLL_SSC_EN,
			   FIELD_PREP(CMN_ROPLL_SSC_EN, dp->EnableSpreadSpectrum));
	regmap_update_bits(udphy->pma_regmap, CMN_DP_RSTN_OFFSET, CMN_DP_CMN_RSTN,
			   FIELD_PREP(CMN_DP_CMN_RSTN, 0x1));

	ret = regmap_read_poll_timeout(udphy->pma_regmap, CMN_ANA_ROPLL_DONE_OFFSET, val,
				       FIELD_GET(CMN_ANA_ROPLL_LOCK_DONE, val) &&
				       FIELD_GET(CMN_ANA_ROPLL_AFC_DONE, val),
				       0, 1000);
	if (ret) {
		printf("ROPLL is not lock\n");
		return ret;
	}

	return 0;
}

static void rk3588_dp_phy_set_voltage(struct rockchip_udphy *udphy, u8 bw,
				      u32 voltage, u32 pre, u32 lane)
{
	u32 offset = 0x800 * lane;
	u32 val;
	const struct rockchip_udphy_cfg *cfg = udphy->cfgs;
	const struct dp_tx_drv_ctrl (*dp_ctrl)[4];

	dp_ctrl = cfg->dp_tx_ctrl_cfg[bw];
	val = dp_ctrl[voltage][pre].trsv_reg0204;
	regmap_write(udphy->pma_regmap, 0x0810 + offset, val);

	val = dp_ctrl[voltage][pre].trsv_reg0205;
	regmap_write(udphy->pma_regmap, 0x0814 + offset, val);

	val = dp_ctrl[voltage][pre].trsv_reg0206;
	regmap_write(udphy->pma_regmap, 0x0818 + offset, val);

	val = dp_ctrl[voltage][pre].trsv_reg0207;
	regmap_write(udphy->pma_regmap, 0x081c + offset, val);
}

static int rk3588_dp_phy_set_voltages(struct rockchip_udphy *udphy,
				      DP_PHY_CONFIGURATION *dp)
{
	u32 i, lane;

	for (i = 0; i < dp->LaneCount; i++) {
		lane = udphy->dp_lane_sel[i];
		switch (dp->LinkRate) {
		case 1620:
		case 2700:
			regmap_update_bits(udphy->pma_regmap, TRSV_ANA_TX_CLK_OFFSET_N(lane),
					   LN_ANA_TX_SER_TXCLK_INV,
					   FIELD_PREP(LN_ANA_TX_SER_TXCLK_INV,
						      udphy->lane_mux_sel[lane]));
			break;
		case 5400:
		case 8100:
			regmap_update_bits(udphy->pma_regmap, TRSV_ANA_TX_CLK_OFFSET_N(lane),
					   LN_ANA_TX_SER_TXCLK_INV,
					   FIELD_PREP(LN_ANA_TX_SER_TXCLK_INV, 0x0));
			break;
		}

		rk3588_dp_phy_set_voltage(udphy, udphy->bw, dp->LaneVoltageSwingLevels[i], dp->LanePreEmphasisLevels[i], lane);
	}

	return 0;
}

EFI_STATUS
EFIAPI
DpPhyPowerOn (
	IN DP_PHY_PROTOCOL		*This
	)
{
	struct rockchip_udphy *udphy;
	int ret;

	udphy = ROCKCHIP_UDPHY_FROM_DP_PHY_PROTOCOL (This);

	ret = rockchip_dpphy_power_on (udphy);
	if (ret)
		return EFI_DEVICE_ERROR;

	return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
DpPhyPowerOff (
	IN DP_PHY_PROTOCOL		*This
	)
{
	struct rockchip_udphy *udphy;
	int ret;

	udphy = ROCKCHIP_UDPHY_FROM_DP_PHY_PROTOCOL (This);

	ret = rockchip_dpphy_power_off (udphy);
	if (ret)
		return EFI_DEVICE_ERROR;

	return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
DpPhyConfigure (
	IN DP_PHY_PROTOCOL		*This,
	IN DP_PHY_CONFIGURATION		*Configuration
	)
{
	struct rockchip_udphy *udphy;
	int ret;

	udphy = ROCKCHIP_UDPHY_FROM_DP_PHY_PROTOCOL (This);

	ret = rockchip_dpphy_configure (udphy, Configuration);
	if (ret)
		return EFI_DEVICE_ERROR;

	return EFI_SUCCESS;
}

EFI_STATUS
UsbDpPhySetup (
	IN struct rockchip_udphy *UdPhy,
	IN UINT8 *DpLaneMux,
	IN UINTN DpNumLanes,
	IN UINT32 Usb3State
	)
{
	EFI_STATUS Status;
	int ret = 0;

	// treat default byte array definition as NULL
	if (DpNumLanes == 1 && DpLaneMux[0] == 0) {
		DpLaneMux = NULL;
	}

	UdPhy->hs = Usb3State == USBDP_PHY_USB3_STATE_DISABLED;

	ret = udphy_parse_lane_mux_data(UdPhy, DpLaneMux, DpNumLanes);
	if (ret) {
		DEBUG ((DEBUG_ERROR, "%a: udphy_parse_lane_mux_data errno %d\n", __func__, ret));
		return EFI_INVALID_PARAMETER;
	}
	ret = udphy_clk_init(UdPhy);
	if (ret) {
		DEBUG ((DEBUG_ERROR, "%a: udphy_clk_init errno %d\n", __func__, ret));
		return EFI_DEVICE_ERROR;
	}
	ret = udphy_reset_init(UdPhy);
	if (ret) {
		DEBUG ((DEBUG_ERROR, "%a: udphy_reset_init errno %d\n", __func__, ret));
		return EFI_DEVICE_ERROR;
	}
	ret = rockchip_u3phy_init (UdPhy);
	if (ret) {
		DEBUG ((DEBUG_ERROR, "%a: rockchip_u3phy_init errno %d\n", __func__, ret));
		return EFI_DEVICE_ERROR;
	}

	if (UdPhy->mode & UDPHY_MODE_DP) {
		UdPhy->Signature = UDPHY_SIGNATURE;
		UdPhy->DpPhyProtocol.PowerOn = DpPhyPowerOn;
		UdPhy->DpPhyProtocol.PowerOff = DpPhyPowerOff;
		UdPhy->DpPhyProtocol.Configure = DpPhyConfigure;
		UdPhy->DpPhyProtocol.Id = UdPhy->id;

		Status = gBS->InstallMultipleProtocolInterfaces (&UdPhy->Handle,
				&gDpPhyProtocolGuid, &UdPhy->DpPhyProtocol,
				NULL);

		if (EFI_ERROR (Status)) {
			DEBUG ((DEBUG_ERROR, "%a: Failed to install DP PHY protocol. Status=%r\n",
				__func__, Status));
			return Status;
		}
	}

	return EFI_SUCCESS;
}

static const struct rockchip_udphy_cfg rk3588_udphy_cfgs = {
	.grfcfg	= {
		/* u2phy-grf */
		.bvalid_phy_con		= { 0x0008, 1, 0, 0x2, 0x3 },
		.bvalid_grf_con		= { 0x0010, 3, 2, 0x2, 0x3 },

		/* usb-grf */
		.usb3otg0_cfg		= { 0x001c, 15, 0, 0x1100, 0x0188 },
		.usb3otg1_cfg		= { 0x0034, 15, 0, 0x1100, 0x0188 },

		/* usbdpphy-grf */
		.low_pwrn		= { 0x0004, 13, 13, 0, 1 },
		.rx_lfps		= { 0x0004, 14, 14, 0, 1 },
	},
	.dp_tx_ctrl_cfg = {
		rk3588_dp_tx_drv_ctrl_rbr_hbr,
		rk3588_dp_tx_drv_ctrl_rbr_hbr,
		rk3588_dp_tx_drv_ctrl_hbr2,
		rk3588_dp_tx_drv_ctrl_hbr3,
	},
	.combophy_init = rk3588_udphy_init,
	.dp_phy_set_rate = rk3588_dp_phy_set_rate,
	.dp_phy_set_voltages = rk3588_dp_phy_set_voltages,
	.dplane_enable = rk3588_udphy_dplane_enable,
	.dplane_select = rk3588_udphy_dplane_select,
};

static struct rockchip_udphy usbdp_phy[] = {
	{
		.pma_regmap 		= 0xfed80000 + UDPHY_PMA,
		.u2phygrf		= 0xfd5d0000,
		.udphygrf		= 0xfd5c8000,
		.usbgrf    		= 0xfd5ac000,
		.vogrf			= 0xfd5a6000,

		.rst_init 		= { 0xA08, 8 },
		.rst_cmn 		= { 0xA08, 9 },
		.rst_lane 		= { 0xA08, 10 },
		.rst_pcs_apb 		= { 0xA08, 11 },
		.rst_pma_apb 		= { 0xB20, 2 },

		.max_link_rate          = 8100,

		.id			= 0,

		.cfgs			= &rk3588_udphy_cfgs,
	},
	{
		.pma_regmap 		= 0xfed90000 + UDPHY_PMA,
		.u2phygrf		= 0xfd5d4000,
		.udphygrf		= 0xfd5cc000,
		.usbgrf    		= 0xfd5ac000,
		.vogrf			= 0xfd5a6000,

		.rst_init 		= { 0xA08, 15 },
		.rst_cmn 		= { 0xA0C, 0 },
		.rst_lane 		= { 0xA0C, 1 },
		.rst_pcs_apb 		= { 0xA0C, 2 },
		.rst_pma_apb 		= { 0xB20, 4 },

		.max_link_rate          = 8100,

		.id			= 1,

		.cfgs			= &rk3588_udphy_cfgs,
	},
};

/*
 * USB-C port managed by the firmware (UsbcDp.c): the lane mapping follows
 * the plug orientation and the DisplayPort pin assignment instead of
 * PcdDp0LaneMux, and the controller's HPD input comes from the VO0 GRF.
 */
static void udphy_apply_typec_map(struct rockchip_udphy *udphy,
				  const UDP_TYPEC_MAP *map)
{
	int i;

	for (i = 0; i < 4; i++) {
		udphy->lane_mux_sel[i] = map->LaneMuxDp[i] ? PHY_LANE_MUX_DP : PHY_LANE_MUX_USB;
		udphy->dp_lane_sel[i] = map->DpLaneSel[i];
	}

	udphy->dp_aux_dout_sel = map->AuxInvert ? PHY_AUX_DP_DATA_POL_INVERT : PHY_AUX_DP_DATA_POL_NORMAL;
	udphy->dp_aux_din_sel = udphy->dp_aux_dout_sel;
	udphy->flip = map->UsbRxPad != 0;
	udphy->mode = UDPHY_MODE_DP | (map->Usb ? UDPHY_MODE_USB : 0);
	udphy->DpPhyProtocol.Capabilities.BusWidth = udphy_dplane_get(udphy);
}

static bool udphy_typec_map_differs(struct rockchip_udphy *udphy,
				    const UDP_TYPEC_MAP *map)
{
	int i;
	u8 mode = UDPHY_MODE_DP | (map->Usb ? UDPHY_MODE_USB : 0);

	if (udphy->mode != mode || udphy->flip != (map->UsbRxPad != 0))
		return true;

	for (i = 0; i < 4; i++) {
		if (udphy->lane_mux_sel[i] != (map->LaneMuxDp[i] ? PHY_LANE_MUX_DP : PHY_LANE_MUX_USB) ||
		    udphy->dp_lane_sel[i] != map->DpLaneSel[i])
			return true;
	}

	return udphy->dp_aux_dout_sel != (map->AuxInvert ? PHY_AUX_DP_DATA_POL_INVERT : PHY_AUX_DP_DATA_POL_NORMAL);
}

EFI_STATUS
UsbDpPhyTypecSetup (
	IN UINT32		Id,
	IN CONST UDP_TYPEC_MAP	*Map,
	IN UINT32		Usb3State
	)
{
	struct rockchip_udphy *udphy;
	EFI_STATUS Status;
	int ret;

	if (Id >= ARRAY_SIZE (usbdp_phy))
		return EFI_INVALID_PARAMETER;

	udphy = &usbdp_phy[Id];
	udphy->hs = Usb3State == USBDP_PHY_USB3_STATE_DISABLED;
	udphy_apply_typec_map(udphy, Map);

	ret = udphy_reset_init(udphy);
	if (ret)
		return EFI_DEVICE_ERROR;

	ret = rockchip_u3phy_init (udphy);
	if (ret) {
		DEBUG ((DEBUG_ERROR, "%a: rockchip_u3phy_init errno %d\n", __func__, ret));
		return EFI_DEVICE_ERROR;
	}

	udphy->Signature = UDPHY_SIGNATURE;
	udphy->DpPhyProtocol.PowerOn = DpPhyPowerOn;
	udphy->DpPhyProtocol.PowerOff = DpPhyPowerOff;
	udphy->DpPhyProtocol.Configure = DpPhyConfigure;
	udphy->DpPhyProtocol.Id = udphy->id;
	udphy->DpPhyProtocol.Capabilities.Flags = DP_PHY_FLAG_TYPEC_HPD;

	Status = gBS->InstallMultipleProtocolInterfaces (&udphy->Handle,
			&gDpPhyProtocolGuid, &udphy->DpPhyProtocol,
			NULL);
	if (EFI_ERROR (Status)) {
		DEBUG ((DEBUG_ERROR, "%a: Failed to install DP PHY protocol. Status=%r\n",
			__func__, Status));
	}

	return Status;
}

/*
 * A new orientation or pin assignment after boot (a hot-plug).  The PHY is
 * set up again only when the mapping changed and it was already running;
 * the USB3 port is kept or disabled as the new mode says, and DP is powered
 * again if it was.
 */
VOID
UsbDpPhyTypecApply (
	IN UINT32		Id,
	IN CONST UDP_TYPEC_MAP	*Map
	)
{
	struct rockchip_udphy *udphy;
	u8 status;

	if (Id >= ARRAY_SIZE (usbdp_phy))
		return;

	udphy = &usbdp_phy[Id];
	if (!udphy_typec_map_differs(udphy, Map))
		return;

	status = udphy->status;
	udphy_apply_typec_map(udphy, Map);
	udphy->mode_change = false;
	if (status == UDPHY_MODE_NONE)
		return;

	if (!(udphy->mode & UDPHY_MODE_USB))
		udphy_u3_port_disable(udphy, true);

	udphy_disable(udphy);
	udphy->status = UDPHY_MODE_NONE;
	if (udphy_setup(udphy))
		return;

	if ((udphy->mode & UDPHY_MODE_USB) && !udphy->hs) {
		udphy_u3_port_disable(udphy, false);
		udphy->status |= UDPHY_MODE_USB;
	}

	if (status & UDPHY_MODE_DP) {
		udphy->status |= UDPHY_MODE_DP;
		udphy_dplane_enable(udphy, udphy_dplane_get(udphy));
		udphy_dplane_select(udphy);
	}
}

/*
 * The DP controller's HPD input (VO0_GRF_CON0/CON2 bits 11:10, the vendor
 * kernel's hpd_trigger): released to the HPD pin, or forced low or high.
 */
VOID
UsbDpPhySetHpd (
	IN UINT32	Id,
	IN UINT32	Hpd
	)
{
	struct rockchip_udphy *udphy;
	u32 val;

	if (Id >= ARRAY_SIZE (usbdp_phy))
		return;

	udphy = &usbdp_phy[Id];
	switch (Hpd) {
	case USBDP_PHY_HPD_LOW:
		val = DP_SINK_HPD_SEL;
		break;
	case USBDP_PHY_HPD_HIGH:
		val = DP_SINK_HPD_SEL | DP_SINK_HPD_CFG;
		break;
	default:
		val = 0;
		break;
	}

	regmap_write(udphy->vogrf, udphy->id ? RK3588_GRF_VO0_CON2 : RK3588_GRF_VO0_CON0,
		     ((DP_SINK_HPD_SEL | DP_SINK_HPD_CFG) << 16) | val);
}

/*
 * DP powered in the PHY (lanes enabled, VO0 GRF lane select and AUX
 * polarity), for an OS display driver, if the GOP did not do it.
 */
BOOLEAN
UsbDpPhyDpPowerOn (
	IN UINT32	Id
	)
{
	struct rockchip_udphy *udphy;

	if (Id >= ARRAY_SIZE (usbdp_phy))
		return FALSE;

	udphy = &usbdp_phy[Id];
	if (udphy->status & UDPHY_MODE_DP)
		return TRUE;

	return rockchip_dpphy_power_on(udphy) == 0;
}

/*
 * Returns FALSE, with the two PMA values zero, when the PMA is held in reset
 * and cannot be read (see udphy_pma_accessible).
 */
BOOLEAN
UsbDpPhyDpState (
	IN  UINT32	Id,
	OUT UINT32	*PmaLaneMuxEn,
	OUT UINT32	*GrfCon,
	OUT UINT32	*DpRstn
	)
{
	struct rockchip_udphy *udphy;
	unsigned int val;

	udphy = &usbdp_phy[Id];
	regmap_read(udphy->vogrf, udphy->id ? RK3588_GRF_VO0_CON2 : RK3588_GRF_VO0_CON0, &val);
	*GrfCon = val;
	*PmaLaneMuxEn = 0;
	*DpRstn = 0;
	if (!udphy_pma_accessible(udphy))
		return FALSE;

	regmap_read(udphy->pma_regmap, CMN_LANE_MUX_AND_EN_OFFSET, &val);
	*PmaLaneMuxEn = val;
	regmap_read(udphy->pma_regmap, CMN_DP_RSTN_OFFSET, &val);
	*DpRstn = val;
	return TRUE;
}

/*
 * The DP controller of USBDP PHY Id (DP0 for PHY0, DP1 for PHY1) left to an
 * OS display driver at ExitBootServices, when the alt mode is kept: an ACPI
 * OS has no power domain or clock driver for it. Mainline Linux:
 *  - pm-domains.c rk3588_pm_domains[RK3588_PD_VO0] = DOMAIN_RK3588("vo0",
 *    0x4, BIT(2), 0, 0x0, BIT(26), BIT(17), 0x0, BIT(15), BIT(15), ...) and
 *    rk3588_pmu: rockchip_pd_power(on) = power bit cleared, memory reset
 *    (mem_status_mask), repair status, idle request released.
 *  - clk-rk3588.c: aclk/hclk/pclk_vo0_root, hclk_vo0, pclk_vo0grf
 *    (CLKGATE_CON(55) bits 0 1 3 5 10), clk_aux16m_N (CON(56) bit 2 + N,
 *    CLKSEL_CON(117) [7:0] / [15:8], gpll / (div + 1)), pclk_dpN (bit 4 + N),
 *    clk_dpN (bit 8 + N); rst-rk3588.c SRST_DPN (SOFTRST_CON(56) bit 8 + N).
 *  - rk3588-base.dtsi dp0/dp1: assigned-clock-rates 16 MHz for aux.
 * The OS driver (wddm-mali docs/USBC-DP.md) reads PD_VO0 from the repair
 * status and does not touch the PMU.
 */
#define PMU_PWR_OFFSET            0x14C
#define PMU_REQ_OFFSET            0x10C
#define PMU_ACK_OFFSET            0x118
#define PMU_IDLE_OFFSET           0x120
#define PMU_MEM_PWR_OFFSET        0x1A0
#define PMU_CHAIN_STATUS_OFFSET   0x1F0
#define PMU_MEM_STATUS_OFFSET     0x1F8
#define PMU_REPAIR_STATUS_OFFSET  0x290
#define PD_VO0_P_OFFSET           0x4
#define PD_VO0_PWR                BIT2
#define PD_VO0_MEM                BIT26
#define PD_VO0_REPAIR             BIT17
#define PD_VO0_REQ                BIT15
#define DP_CRU_GATE(x)            ((x) * 4 + 0x800)
#define DP_CRU_CLKSEL(x)          ((x) * 4 + 0x300)
#define DP_CRU_SOFTRST(x)         ((x) * 4 + 0xA00)

STATIC
BOOLEAN
DpPmuPoll (
	IN UINT32	Offset,
	IN UINT32	Mask,
	IN UINT32	Expected
	)
{
	UINT32 Us;

	for (Us = 0; Us < 10000; Us++) {
		if ((MmioRead32 (SYS_PMU_BASE + Offset) & Mask) == Expected)
			return TRUE;
		MicroSecondDelay (1);
	}

	return FALSE;
}

VOID
UsbDpPhyDpControllerForOs (
	IN UINT32	Id
	)
{
	UINT32 Before, Div, Gpll, Pll0, Pll1;

	if (Id > 1)
		return;

	Before = MmioRead32 (SYS_PMU_BASE + PMU_REPAIR_STATUS_OFFSET);
	MmioWrite32 (CRU_BASE + DP_CRU_GATE (55), (BIT0 | BIT1 | BIT3 | BIT5 | BIT10) << 16);
	if ((Before & PD_VO0_REPAIR) == 0) {
		MmioWrite32 (SYS_PMU_BASE + PMU_PWR_OFFSET + PD_VO0_P_OFFSET, PD_VO0_PWR << 16);
		if (DpPmuPoll (PMU_CHAIN_STATUS_OFFSET, PD_VO0_MEM, PD_VO0_MEM)) {
			MicroSecondDelay (20);
			MmioWrite32 (SYS_PMU_BASE + PMU_MEM_PWR_OFFSET + PD_VO0_P_OFFSET, PD_VO0_PWR | (PD_VO0_PWR << 16));
			DpPmuPoll (PMU_MEM_STATUS_OFFSET, PD_VO0_MEM, 0);
			MmioWrite32 (SYS_PMU_BASE + PMU_MEM_PWR_OFFSET + PD_VO0_P_OFFSET, PD_VO0_PWR << 16);
			DpPmuPoll (PMU_MEM_STATUS_OFFSET, PD_VO0_MEM, PD_VO0_MEM);
		}
		if (!DpPmuPoll (PMU_REPAIR_STATUS_OFFSET, PD_VO0_REPAIR, PD_VO0_REPAIR)) {
			DEBUG ((DEBUG_ERROR, "UsbcDp: PD_VO0 did not power on, repair 0x%x\n",
				MmioRead32 (SYS_PMU_BASE + PMU_REPAIR_STATUS_OFFSET)));
			return;
		}
	}
	MmioWrite32 (SYS_PMU_BASE + PMU_REQ_OFFSET, PD_VO0_REQ << 16);
	DpPmuPoll (PMU_ACK_OFFSET, PD_VO0_REQ, 0);
	DpPmuPoll (PMU_IDLE_OFFSET, PD_VO0_REQ, 0);

	MmioWrite32 (CRU_BASE + DP_CRU_GATE (56), ((BIT2 | BIT4 | BIT8) << Id) << 16);
	// GPLL from PLL_CON(112..113) (pll_rk3588: 24 MHz * m / p >> s), in kHz
	Pll0 = MmioRead32 (CRU_BASE + 0x1C0);
	Pll1 = MmioRead32 (CRU_BASE + 0x1C4);
	Gpll = ((Pll1 & 0x3F) != 0) ? ((24000 * (Pll0 & 0x3FF) / (Pll1 & 0x3F)) >> ((Pll1 >> 6) & 7)) : 0;
	if (Gpll < 100000)
		Gpll = 1188000;
	Div = (Gpll + 16000 - 1) / 16000 - 1;
	MmioWrite32 (CRU_BASE + DP_CRU_CLKSEL (117), (0xFFU << (16 + 8 * Id)) | (Div << (8 * Id)));
	MmioWrite32 (CRU_BASE + DP_CRU_SOFTRST (56), (BIT8 << Id) << 16);

	DEBUG ((DEBUG_INFO, "UsbcDp: DP%u for the OS: PD_VO0 repair 0x%x -> 0x%x, idle 0x%x, gate55 0x%x gate56 0x%x clksel117 0x%x\n",
		Id, Before, MmioRead32 (SYS_PMU_BASE + PMU_REPAIR_STATUS_OFFSET),
		MmioRead32 (SYS_PMU_BASE + PMU_IDLE_OFFSET),
		MmioRead32 (CRU_BASE + DP_CRU_GATE (55)), MmioRead32 (CRU_BASE + DP_CRU_GATE (56)),
		MmioRead32 (CRU_BASE + DP_CRU_CLKSEL (117))));
}

EFI_STATUS
EFIAPI
UsbDpPhyDxeInitialize (
	IN EFI_HANDLE          ImageHandle,
	IN EFI_SYSTEM_TABLE    *SystemTable
	)
{
	if (PcdGetBool (PcdUsbDpPhy0Supported) &&
	    EFI_ERROR (UsbcDpInit (0, PcdGet32 (PcdUsbDpPhy0Usb3State)))) {
		UsbDpPhySetup (&usbdp_phy[0],
			PcdGetPtr (PcdDp0LaneMux),
			PcdGetSize (PcdDp0LaneMux),
			PcdGet32 (PcdUsbDpPhy0Usb3State)
		);
	}

	if (PcdGetBool (PcdUsbDpPhy1Supported) &&
	    EFI_ERROR (UsbcDpInit (1, PcdGet32 (PcdUsbDpPhy1Usb3State)))) {
		UsbDpPhySetup (&usbdp_phy[1],
			PcdGetPtr (PcdDp1LaneMux),
			PcdGetSize (PcdDp1LaneMux),
			PcdGet32 (PcdUsbDpPhy1Usb3State)
		);
	}

  	return EFI_SUCCESS;
}
