/** @file
 *
 *  HDMI audio preset for RK3588 HDMI0 and HDMI1: a fixed 48 kHz, 2-channel
 *  L-PCM configuration of the DW-HDMI-QP audio path, and the i2s5_8ch
 *  (HDMI0) or i2s6_8ch (HDMI1) master clock that feeds it, programmed once
 *  at ExitBootServices for each port GOP left linked to a sink with audio.
 *
 *  Ported from the RK3576 preset (edk2-rk3576, same file name).  The HDMI
 *  controller is the same DW-HDMI-QP IP with the same register map, so the
 *  controller writes are unchanged; the clock setup, the audio interface
 *  and the power domain are RK3588's.
 *
 *  Why it is here.  Windows has no driver for the HDMI controller: GOP sets
 *  the mode and nothing touches the controller after the firmware hands
 *  over.  So whoever wants HDMI audio under Windows has to find the
 *  controller already carrying it.  With the controller set up here, the
 *  audio driver (worproject rk3xi2sbus + csaudiork3x, "hdmi" topology) only
 *  has to run i2s5_8ch or i2s6_8ch as an I2S bit-clock master at 48 kHz and
 *  feed it by DMA.
 *
 *  The hardware path, from mainline Linux (rk3588-base.dtsi for HDMI0,
 *  rk3588-extra.dtsi for HDMI1):
 *
 *    hdmi0_sound: simple-audio-card, format "i2s", cpu = <&i2s5_8ch>,
 *      codec = <&hdmi0>.
 *    i2s5_8ch: i2s@fddf0000, GIC SPI 185, clocks MCLK_I2S5_8CH_TX,
 *      HCLK_I2S5_8CH, dmas = <&dmac2 2> (tx only), power domain PD_VO1,
 *      assigned-clock-parents CLK_I2S5_8CH_TX_SRC = PLL_AUPLL.
 *    hdmi0: hdmi@fde80000, whose "aud" clock is MCLK_I2S5_8CH_TX, PD_VO1.
 *
 *    hdmi1_sound: simple-audio-card, format "i2s", cpu = <&i2s6_8ch>,
 *      codec = <&hdmi1>.
 *    i2s6_8ch: i2s@fddf4000, GIC SPI 186, clocks MCLK_I2S6_8CH_TX,
 *      HCLK_I2S6_8CH, dmas = <&dmac2 4> (tx only), power domain PD_VO1,
 *      assigned-clock-parents CLK_I2S6_8CH_TX_SRC = PLL_AUPLL.
 *    hdmi1: hdmi@fdea0000, whose "aud" clock is MCLK_I2S6_8CH_TX, PD_VO1.
 *
 *  Both ports and both I2S blocks are in PD_VO1.  The I2S output reaches
 *  the HDMI controller inside the SoC once I2S_SEL is set in VO1_GRF_CON3
 *  (HDMI0) or VO1_GRF_CON6 (HDMI1), which DwHdmiQpSetIomux already does
 *  (mainline dw_hdmi_qp-rockchip.c dw_hdmi_qp_rk3588_io_init).
 *
 *  When it runs.  DwHdmiQpConnectorEnable records each HDMI link GOP ended
 *  with, and decides there whether the preset will run on that port,
 *  because the decision can still be stored in a variable then: the link is
 *  up, it is HDMI (not DVI), the sink's EDID declares basic audio, PD_VO1 is
 *  on and an exact 12.288 MHz can be made.  The result goes to a volatile
 *  variable per port (gRK3588TokenSpaceGuid, UINT32, HDMI_AUDIO_PRESET_*),
 *  readable from Windows: "HdmiAudioPreset" for HDMI0, as before, and
 *  "HdmiAudioPreset1" for HDMI1.  At ExitBootServices the CRU and
 *  controller writes are done for every port that will run, unless the OS
 *  is Linux.  The two ports share nothing but the PLL, which is only read.
 *
 *  What is written, in this order, and nothing else:
 *
 *  CRU (base 0xFD7C0000), all from mainline clk-rk3588.c / rst-rk3588.c:
 *
 *  HDMI0, i2s5_8ch:
 *
 *    0x0530 CLKSEL_CON140  [10] clk_i2s5_8ch_tx_src parent (0 GPLL, 1 AUPLL),
 *                          [9:5] divider - 1 = 0
 *    0x0534 CLKSEL_CON141  clk_i2s5_8ch_tx_frac = (num << 16) | den
 *                          (AUPLL 786.432 MHz: 1 / 64, exact)
 *    0x0538 CLKSEL_CON142  [1:0] clk_i2s5_8ch_tx = 1 (the fraction)
 *    0x08F8 GATE_CON62     ungate tx_src (6), tx_frac (7),
 *                          mclk_i2s5_8ch_tx (8), hclk_i2s5_8ch (12)
 *    0x0AF8 SOFTRST_CON62  release SRST_M_I2S5_8CH_TX (8) and
 *                          SRST_H_I2S5_8CH (12), only if they are asserted
 *
 *  HDMI1, i2s6_8ch:
 *
 *    0x0540 CLKSEL_CON144  [8] clk_i2s6_8ch_tx_src parent (0 GPLL, 1 AUPLL),
 *                          [7:3] divider - 1 = 0
 *    0x0544 CLKSEL_CON145  clk_i2s6_8ch_tx_frac = (num << 16) | den
 *    0x0548 CLKSEL_CON146  [1:0] clk_i2s6_8ch_tx = 1 (the fraction); the
 *                          rest of the register (i2s6 rx) is masked off
 *    0x08F8 GATE_CON62     ungate tx_src (13), tx_frac (14),
 *                          mclk_i2s6_8ch_tx (15)
 *    0x08FC GATE_CON63     ungate hclk_i2s6_8ch (3)
 *    0x0AF8 SOFTRST_CON62  release SRST_M_I2S6_8CH_TX (15), if asserted
 *    0x0AFC SOFTRST_CON63  release SRST_H_I2S6_8CH (3), if asserted
 *
 *  CLKSEL_CON142 = 1 and CLKSEL_CON146 = 1 are the markers the ACPI devices
 *  \_SB.I2S5 and \_SB.I2S6 test in _STA (with PD_VO1 on): nothing else in
 *  this firmware selects the fraction for i2s5 or i2s6, so a port on which
 *  the preset did not run publishes no I2S device.
 *
 *  No PLL is reprogrammed.  RK3588Dxe sets AUPLL to 786.432 MHz; the rate is
 *  read back from the PLL registers anyway and the fraction is used only if
 *  it is exact (GPLL is tried next).
 *
 *  DW-HDMI-QP (HDMI0 at 0xFDE80000, HDMI1 at 0xFDEA0000; the same writes on
 *  either), mainline dw-hdmi-qp.c audio_startup,
 *  audio_prepare and write_audio_infoframe, for 2 channels at 48 kHz in
 *  32-bit I2S slots:
 *
 *    0x0044 GLOBAL_SWDISABLE        clear AVP_DATAPATH_PACKET_AUDIO_SWDISABLE
 *                                   (bit 10), read-modify-write
 *    0x0040 GLOBAL_SWRESET_REQUEST  AVP_DATAPATH_PACKET_AUDIO_SWINIT_P (bit 10,
 *                                   self-clearing)
 *    0x0AA8 PKTSCHED_PKT_EN         clear ACR, AUDS, AMD, AUDI, read-modify-write
 *    0x082C AUDIO_INTERFACE_CONTROL0  AUDIO_FIFO_CLR_P
 *    0x0820 AUDIO_INTERFACE_CONFIG0   0x00000015: I2S, FIFO init on overflow,
 *                                     I2S line 0, BPCUV internal, ASP
 *    0x0E40 AUDPKT_ACR_CONTROL0     N = 6144
 *    0x0E44 AUDPKT_ACR_CONTROL1     CTS override = TMDS / 1000, CTS_OVR_EN
 *    0x0E60 AUDPKT_CHSTATUS_OVR0    0x00000004 (CS0 not copyright, CS1 general)
 *    0x0E64 AUDPKT_CHSTATUS_OVR1    CS3 48 kHz, CS4 word length from
 *                                   PcdHdmiAudioWordLength: 0x0202 for 16 bits,
 *                                   0x0B02 for 24 bits
 *    0x0E20 AUDPKT_CONTROL0         0x00001001 (PBIT_FORCE_EN, CHSTATUS_OVR_EN)
 *    0x0C20 PKT_AUDI_CONTENTS0      0x000A0100 (HB1 version 1, HB2 length 10)
 *    0x0C24 PKT_AUDI_CONTENTS1      0x00000170 (PB0 checksum, PB1 CC = 2 ch)
 *    0x0C28 PKT_AUDI_CONTENTS2      0 (CA 0: FL FR)
 *    0x0C2C PKT_AUDI_CONTENTS3      0
 *    0x0AA8 PKTSCHED_PKT_EN         set ACR, AUDI, then AUDS, read-modify-write
 *
 *  AMD (audio metadata) is not enabled, as in the RK3576 preset: it only
 *  carries 3D and multi-stream audio metadata.
 *
 *  CTS is overridden: with N = 6144 at 48 kHz, CTS = f_TMDS / 1000 exactly
 *  for every mode (148500 at 1080p60), and the ACR packets stay valid while
 *  the I2S is stopped and before Windows loads a driver.
 *
 *  NOT RUN ON HARDWARE.  It compiles.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/RockchipDisplayLib.h>
#include <Library/DwHdmiQpLib.h>
#include <Guid/EventGroup.h>
#include <Protocol/ExitBootServicesOsNotify.h>

#include <VarStoreData.h>

//
// CRU, mainline clk-rk3588.c.
//
#define AUD_CRU_BASE             0xFD7C0000UL
#define AUD_CRU_AUPLL_CON0       (AUD_CRU_BASE + 0x0180)   // PLL_CON(96)
#define AUD_CRU_GPLL_CON0        (AUD_CRU_BASE + 0x01C0)   // PLL_CON(112)
#define AUD_CRU_MODE_CON00       (AUD_CRU_BASE + 0x0280)
#define AUD_CRU_AUPLL_MODE_SHIFT 6
#define AUD_CRU_GPLL_MODE_SHIFT  2
#define AUD_CRU_CLKSEL_CON140    (AUD_CRU_BASE + 0x0530)   // i2s5 tx src mux/div
#define AUD_CRU_CLKSEL_CON141    (AUD_CRU_BASE + 0x0534)   // i2s5 tx frac num/den
#define AUD_CRU_CLKSEL_CON142    (AUD_CRU_BASE + 0x0538)   // i2s5 tx mux
#define AUD_CRU_CLKSEL_CON144    (AUD_CRU_BASE + 0x0540)   // i2s6 tx src mux/div
#define AUD_CRU_CLKSEL_CON145    (AUD_CRU_BASE + 0x0544)   // i2s6 tx frac num/den
#define AUD_CRU_CLKSEL_CON146    (AUD_CRU_BASE + 0x0548)   // i2s6 tx mux (and rx src)
#define AUD_CRU_GATE_CON62       (AUD_CRU_BASE + 0x08F8)
#define AUD_CRU_GATE_CON63       (AUD_CRU_BASE + 0x08FC)
#define AUD_CRU_SOFTRST_CON62    (AUD_CRU_BASE + 0x0AF8)
#define AUD_CRU_SOFTRST_CON63    (AUD_CRU_BASE + 0x0AFC)

#define AUD_OSC_HZ               24000000U

#define AUD_SRC_SEL_GPLL         0                          // gpll_aupll_p
#define AUD_SRC_SEL_AUPLL        1
#define AUD_MUX_FRAC             1                          // clk_i2sN_8ch_tx_p[1]

//
// i2s5_8ch (HDMI0), clk-rk3588.c CLK_I2S5_8CH_TX_SRC / _FRAC / MCLK, HCLK.
//
#define AUD_I2S5_SRC_SEL_SHIFT   10                         // CLKSEL_CON140
#define AUD_I2S5_SRC_DIV_SHIFT   5
#define AUD_I2S5_SRC_MASK        (BIT10 | (0x1F << 5))
#define AUD_I2S5_GATES           (BIT6 | BIT7 | BIT8 | BIT12)   // GATE_CON62
#define AUD_I2S5_RESETS          (BIT8 | BIT12)             // SOFTRST_CON62

//
// i2s6_8ch (HDMI1), clk-rk3588.c CLK_I2S6_8CH_TX_SRC / _FRAC / MCLK, HCLK.
//
#define AUD_I2S6_SRC_SEL_SHIFT   8                          // CLKSEL_CON144
#define AUD_I2S6_SRC_DIV_SHIFT   3
#define AUD_I2S6_SRC_MASK        (BIT8 | (0x1F << 3))
#define AUD_I2S6_GATES0          (BIT13 | BIT14 | BIT15)    // GATE_CON62
#define AUD_I2S6_GATES1          BIT3                       // GATE_CON63
#define AUD_I2S6_RESETS0         BIT15                      // SOFTRST_CON62
#define AUD_I2S6_RESETS1         BIT3                       // SOFTRST_CON63

//
// PD_VO1 status: PMU1 base 0xFD8D8000, repair status 0x290 bit 18, 1 = on
// (mainline pm-domains.c rk3588_pm_domains / rockchip_pmu_domain_is_on).
//
#define AUD_PMU_REPAIR_STATUS    0xFD8D8290UL
#define AUD_PD_VO1_ON            BIT18

#define AUD_HIWORD(Mask, Val)    (((UINT32)(Mask) << 16) | (UINT32)(Val))

//
// The stream this sets up.  MCLK = 256 fs: worproject's csaudiork3x sets
// I2S_CLKDIV TXM = 4 and TSD = 64, so the bit clock is 3.072 MHz = 64 fs.
//
#define AUD_RATE_HZ              48000U
#define AUD_MCLK_HZ              (256U * AUD_RATE_HZ)      // 12.288 MHz
#define AUD_ACR_N                6144U

//
// DW-HDMI-QP fields the shared header does not define.
//
#ifndef AUDPKT_PBIT_FORCE_EN
#define AUDPKT_PBIT_FORCE_EN     BIT(12)
#endif

#define AUD_IF_CONFIG0_VALUE     (AUD_IF_I2S | AUD_FIFO_INIT_ON_OVF_EN | \
                                  I2S_LINES_EN (0) | I2S_BPCUV_RCV_DIS | AUD_ASP)

//
// IEC 60958 consumer channel status, as snd_pcm_create_iec958_consumer()
// fills it for 48 kHz (Linux sound/core/pcm_iec958.c):
//   CS0 = IEC958_AES0_CON_NOT_COPYRIGHT (0x04)
//   CS1 = IEC958_AES1_CON_GENERAL (0x00)
//   CS3 = IEC958_AES3_CON_FS_48000 (0x02)
//   CS4 = 16 bits: IEC958_AES4_CON_WORDLEN_20_16 (0x02)
//         24 bits: IEC958_AES4_CON_WORDLEN_24_20 | _MAX_WORDLEN_24 (0x0B)
// OVR0 holds { RSV, RSV, CS1, CS0 } and OVR1 { CS6, CS5, CS4, CS3 }.  The
// word length must match what the audio driver sends: worproject's
// csaudiork3x sets I2S_TXCR VDW(16).
//
#define AUD_CHSTATUS_OVR0        0x00000004U
#define AUD_CHSTATUS_CS3_48K     0x02U
#define AUD_CHSTATUS_CS4_16BIT   0x02U
#define AUD_CHSTATUS_CS4_24BIT   0x0BU

//
// Audio InfoFrame, as hdmi_audio_infoframe_pack() builds it for 2 channels
// with everything else "refer to stream header": HB0 0x84, HB1 0x01,
// HB2 0x0A, PB1 = channels - 1 = 0x01, PB2..PB10 = 0.  Checksum:
// 0x100 - (0x84 + 0x01 + 0x0A + 0x01) = 0x70.
//
#define AUD_AUDI_CONTENTS0       0x000A0100U
#define AUD_AUDI_CONTENTS1       0x00000170U
#define AUD_AUDI_CONTENTS2       0x00000000U
#define AUD_AUDI_CONTENTS3       0x00000000U

#define AUD_PKT_ALL_AUDIO        (PKTSCHED_ACR_TX_EN | PKTSCHED_AUDS_TX_EN | \
                                  PKTSCHED_AMD_TX_EN | PKTSCHED_AUDI_TX_EN)

//
// The decision, as stored in the per-port variable ("HdmiAudioPreset" for
// HDMI0, "HdmiAudioPreset1" for HDMI1).  A port's variable is absent when
// that port was never enabled (no monitor on it, or the preset is compiled
// out).
//
#define HDMI_AUDIO_PRESET_WILL_RUN     0
#define HDMI_AUDIO_PRESET_LINK_DOWN    1
#define HDMI_AUDIO_PRESET_DVI          2
#define HDMI_AUDIO_PRESET_NO_AUDIO     3
#define HDMI_AUDIO_PRESET_PD_VO1_OFF   4
#define HDMI_AUDIO_PRESET_NO_MCLK      5

//
// The CRU side of one port: which I2S block feeds it and that block's
// clock, gate and reset registers.  A port with one gate or reset register
// has 0 in the second mask.
//
typedef struct {
  CONST CHAR16    *Variable;
  CONST CHAR8     *I2sName;
  UINTN           SrcReg;
  UINT32          SrcSelShift;
  UINT32          SrcDivShift;
  UINT32          SrcMask;
  UINTN           FracReg;
  UINTN           MuxReg;
  UINTN           GateReg0;
  UINT32          Gates0;
  UINTN           GateReg1;
  UINT32          Gates1;
  UINTN           ResetReg0;
  UINT32          Resets0;
  UINTN           ResetReg1;
  UINT32          Resets1;
} DW_HDMI_QP_AUDIO_PORT;

STATIC CONST DW_HDMI_QP_AUDIO_PORT  mAudioPorts[] = {
  {
    L"HdmiAudioPreset",  "i2s5",
    AUD_CRU_CLKSEL_CON140, AUD_I2S5_SRC_SEL_SHIFT, AUD_I2S5_SRC_DIV_SHIFT, AUD_I2S5_SRC_MASK,
    AUD_CRU_CLKSEL_CON141, AUD_CRU_CLKSEL_CON142,
    AUD_CRU_GATE_CON62, AUD_I2S5_GATES, AUD_CRU_GATE_CON63, 0,
    AUD_CRU_SOFTRST_CON62, AUD_I2S5_RESETS, AUD_CRU_SOFTRST_CON63, 0,
  },
  {
    L"HdmiAudioPreset1", "i2s6",
    AUD_CRU_CLKSEL_CON144, AUD_I2S6_SRC_SEL_SHIFT, AUD_I2S6_SRC_DIV_SHIFT, AUD_I2S6_SRC_MASK,
    AUD_CRU_CLKSEL_CON145, AUD_CRU_CLKSEL_CON146,
    AUD_CRU_GATE_CON62, AUD_I2S6_GATES0, AUD_CRU_GATE_CON63, AUD_I2S6_GATES1,
    AUD_CRU_SOFTRST_CON62, AUD_I2S6_RESETS0, AUD_CRU_SOFTRST_CON63, AUD_I2S6_RESETS1,
  },
};

#define AUD_PORT_COUNT  (sizeof (mAudioPorts) / sizeof (mAudioPorts[0]))

//
// What DwHdmiQpConnectorEnable ended with on each port, and the clock it
// worked out.  Copied, not pointed at: the display state belongs to GOP.
//
typedef struct {
  BOOLEAN    Valid;
  UINTN      Base;
  UINT32     ClockKhz;
  UINT32     HDisplay;
  UINT32     VDisplay;
  UINT32     VRefresh;
  UINT32     SrcSel;
  UINT32     Parent;
  UINT32     Num;
  UINT32     Den;
} DW_HDMI_QP_AUDIO_LINK;

STATIC DW_HDMI_QP_AUDIO_LINK  mAudioLink[AUD_PORT_COUNT];
STATIC EFI_EVENT              mAudioExitBootServicesEvent = NULL;

//
// The OS being started, from ExitBootServicesHookDxe, whose handlers run
// before the ExitBootServices event group.  Linux programs HDMI audio
// itself, so the hardware is left alone then.
//
STATIC EXIT_BOOT_SERVICES_OS_TYPE  mAudioOsType       = ExitBootServicesOsUnknown;
STATIC BOOLEAN                     mAudioOsRegistered = FALSE;

STATIC
VOID
EFIAPI
DwHdmiQpAudioOsHandler (
  IN EXIT_BOOT_SERVICES_OS_CONTEXT  *Context
  )
{
  mAudioOsType = Context->OsType;
}

STATIC
VOID
DwHdmiQpAudioRegisterOsHandler (
  VOID
  )
{
  EFI_STATUS                             Status;
  EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL  *Notify;

  if (mAudioOsRegistered) {
    return;
  }

  Status = gBS->LocateProtocol (&gExitBootServicesOsNotifyProtocolGuid, NULL, (VOID **)&Notify);
  if (!EFI_ERROR (Status)) {
    Status = Notify->RegisterHandler (Notify, DwHdmiQpAudioOsHandler);
  }

  if (!EFI_ERROR (Status) || (Status == EFI_ALREADY_STARTED)) {
    mAudioOsRegistered = TRUE;
  }
}

STATIC
VOID
DwHdmiQpAudioRecord (
  IN UINT32  Port,
  IN UINT32  Result
  )
{
  EFI_STATUS  Status;

  Status = gRT->SetVariable (
                  (CHAR16 *)mAudioPorts[Port].Variable,
                  &gRK3588TokenSpaceGuid,
                  EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                  sizeof (Result),
                  &Result
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "HdmiAudio: cannot store the HDMI%u result %u: %r\n", Port, Result, Status));
  }
}

/**
  Whether the sink's EDID declares basic audio: a CEA-861 extension (tag
  0x02, revision 2 or later) with byte 3 bit 6 set.  That bit means the sink
  accepts 2-channel L-PCM at 32, 44.1 and 48 kHz, which is all this sends.
**/
STATIC
BOOLEAN
DwHdmiQpAudioSinkHasBasicAudio (
  IN CONST UINT8  *Edid
  )
{
  UINTN  Extensions;
  UINTN  Index;

  Extensions = Edid[126];
  if (Extensions > EDID_MAX_EXTENSION_BLOCKS) {
    Extensions = EDID_MAX_EXTENSION_BLOCKS;
  }

  for (Index = 1; Index <= Extensions; Index++) {
    CONST UINT8  *Block = Edid + Index * EDID_BLOCK_SIZE;

    if ((Block[0] == 0x02) && (Block[1] >= 2) && ((Block[3] & BIT6) != 0)) {
      return TRUE;
    }
  }

  return FALSE;
}

/**
  Rate of an RK3588 integer/fractional PLL from its registers:
  Fout = 24 MHz * (M + K / 65536) / (P * 2^S).  Returns 0 when the PLL is
  not in normal mode, is bypassed, or the registers make no sense.
**/
STATIC
UINT32
DwHdmiQpAudioPllRate (
  IN UINTN  Con0,
  IN UINTN  ModeShift
  )
{
  UINT32  Con0Val;
  UINT32  Con1Val;
  UINT32  M;
  UINT32  P;
  UINT32  S;
  INT16   K;
  UINT64  Rate;

  if (((MmioRead32 (AUD_CRU_MODE_CON00) >> ModeShift) & 0x3) != 1) {
    return 0;
  }

  Con0Val = MmioRead32 (Con0);
  Con1Val = MmioRead32 (Con0 + 4);
  K       = (INT16)(MmioRead32 (Con0 + 8) & 0xFFFF);

  if ((Con0Val & BIT15) != 0) {
    return 0;
  }

  M = Con0Val & 0x3FF;
  P = Con1Val & 0x3F;
  S = (Con1Val >> 6) & 0x7;
  if ((M == 0) || (P == 0)) {
    return 0;
  }

  Rate = MultU64x32 ((UINT64)AUD_OSC_HZ, M);
  if (K != 0) {
    Rate += DivS64x64Remainder (MultS64x64 ((INT64)AUD_OSC_HZ, K), 65536, NULL);
  }

  return (UINT32)DivU64x32 (Rate, P << S);
}

STATIC
UINT32
DwHdmiQpAudioGcd (
  IN UINT32  A,
  IN UINT32  B
  )
{
  while (B != 0) {
    UINT32  T = A % B;

    A = B;
    B = T;
  }

  return A;
}

/**
  Find an exact fraction Num/Den with Parent * Num / Den = Target and both
  within the 16-bit fields of the divider, with the parent at least 20
  times the output (Linux rockchip_fractional_approximation).
**/
STATIC
BOOLEAN
DwHdmiQpAudioExactFraction (
  IN  UINT32  Parent,
  IN  UINT32  Target,
  OUT UINT32  *Num,
  OUT UINT32  *Den
  )
{
  UINT32  G;

  if ((Parent == 0) || (Parent < 20U * Target)) {
    return FALSE;
  }

  G    = DwHdmiQpAudioGcd (Parent, Target);
  *Num = Target / G;
  *Den = Parent / G;

  return (*Num <= 0xFFFF) && (*Den <= 0xFFFF);
}

/**
  Pick the MCLK source of a port's I2S block: AUPLL (mainline's assigned
  parent for both i2s5 and i2s6) or GPLL, divider 1, and the exact fraction
  to 12.288 MHz.  Reads only.
**/
STATIC
BOOLEAN
DwHdmiQpAudioPlanMclk (
  OUT DW_HDMI_QP_AUDIO_LINK  *Link
  )
{
  UINT32  Aupll;
  UINT32  Gpll;

  Aupll = DwHdmiQpAudioPllRate (AUD_CRU_AUPLL_CON0, AUD_CRU_AUPLL_MODE_SHIFT);
  Gpll  = DwHdmiQpAudioPllRate (AUD_CRU_GPLL_CON0, AUD_CRU_GPLL_MODE_SHIFT);

  if (DwHdmiQpAudioExactFraction (Aupll, AUD_MCLK_HZ, &Link->Num, &Link->Den)) {
    Link->SrcSel = AUD_SRC_SEL_AUPLL;
    Link->Parent = Aupll;
    return TRUE;
  }

  if (DwHdmiQpAudioExactFraction (Gpll, AUD_MCLK_HZ, &Link->Num, &Link->Den)) {
    Link->SrcSel = AUD_SRC_SEL_GPLL;
    Link->Parent = Gpll;
    return TRUE;
  }

  DEBUG ((DEBUG_WARN, "HdmiAudio: no exact 12.288 MHz from AUPLL %u or GPLL %u Hz, no audio\n",
          Aupll, Gpll));
  return FALSE;
}

VOID
DwHdmiQpAudioNoteLink (
  IN struct DwHdmiQpDevice  *Hdmi,
  IN DISPLAY_STATE          *DisplayState,
  IN EFI_STATUS             Status
  )
{
  CONNECTOR_STATE        *ConnectorState;
  DW_HDMI_QP_AUDIO_LINK  *Link;
  UINT32                 Port;

  if (!FixedPcdGetBool (PcdHdmiAudioPreset)) {
    return;
  }

  //
  // HDMI0 (i2s5_8ch) and HDMI1 (i2s6_8ch); each port has its own record
  // and its own variable, so one port never changes the other's.
  //
  Port = Hdmi->Id;
  if (Port >= AUD_PORT_COUNT) {
    return;
  }

  ConnectorState = &DisplayState->ConnectorState;
  Link           = &mAudioLink[Port];
  Link->Valid    = FALSE;

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "HdmiAudio: HDMI%u link not up (%r), no audio\n", Port, Status));
    DwHdmiQpAudioRecord (Port, HDMI_AUDIO_PRESET_LINK_DOWN);
    return;
  }

  //
  // Data islands are only allowed on an HDMI link.  DwHdmiQpSetup runs the
  // link as DVI on an explicit user choice; a sink with no HDMI VSDB is a
  // DVI sink whatever the link mode is.
  //
  if ((Hdmi->SignalingMode == HDMI_SIGNALING_MODE_DVI) || !ConnectorState->SinkInfo.IsHdmi) {
    DEBUG ((DEBUG_INFO, "HdmiAudio: HDMI%u DVI link or DVI sink, no audio\n", Port));
    DwHdmiQpAudioRecord (Port, HDMI_AUDIO_PRESET_DVI);
    return;
  }

  if (!DwHdmiQpAudioSinkHasBasicAudio (ConnectorState->Edid)) {
    DEBUG ((DEBUG_INFO, "HdmiAudio: the HDMI%u sink's EDID declares no basic audio, no audio\n", Port));
    DwHdmiQpAudioRecord (Port, HDMI_AUDIO_PRESET_NO_AUDIO);
    return;
  }

  //
  // hclk_i2s5 and hclk_i2s6 hang off hclk_vo1: with PD_VO1 off an I2S or
  // HDMI controller access aborts.  GOP just drove the port, so this is a
  // sanity check.
  //
  if ((MmioRead32 (AUD_PMU_REPAIR_STATUS) & AUD_PD_VO1_ON) == 0) {
    DEBUG ((DEBUG_WARN, "HdmiAudio: PD_VO1 is off, no audio on HDMI%u\n", Port));
    DwHdmiQpAudioRecord (Port, HDMI_AUDIO_PRESET_PD_VO1_OFF);
    return;
  }

  if (!DwHdmiQpAudioPlanMclk (Link)) {
    DwHdmiQpAudioRecord (Port, HDMI_AUDIO_PRESET_NO_MCLK);
    return;
  }

  Link->Base     = Hdmi->Base;
  Link->ClockKhz = ConnectorState->DisplayMode.Clock;
  Link->HDisplay = ConnectorState->DisplayMode.HDisplay;
  Link->VDisplay = ConnectorState->DisplayMode.VDisplay;
  Link->VRefresh = ConnectorState->DisplayMode.VRefresh;
  Link->Valid    = TRUE;

  DEBUG ((DEBUG_INFO, "HdmiAudio: HDMI%u %ux%u, TMDS %u kHz, sink has audio; preset (%a) at ExitBootServices\n",
          Port, Link->HDisplay, Link->VDisplay, Link->ClockKhz, mAudioPorts[Port].I2sName));
  DwHdmiQpAudioRecord (Port, HDMI_AUDIO_PRESET_WILL_RUN);

  //
  // At connector enable (BDS), long after ExitBootServicesHookDxe installed
  // its protocol.
  //
  DwHdmiQpAudioRegisterOsHandler ();
}

/**
  Release the reset bits of Mask in a CRU SOFTRST register that are
  asserted, and return them.
**/
STATIC
UINT32
DwHdmiQpAudioReleaseResets (
  IN UINTN   Reg,
  IN UINT32  Mask
  )
{
  UINT32  Asserted;

  if (Mask == 0) {
    return 0;
  }

  Asserted = MmioRead32 (Reg) & Mask;
  if (Asserted != 0) {
    MmioWrite32 (Reg, AUD_HIWORD (Asserted, 0));
  }

  return Asserted;
}

/**
  mclk_i2sN_8ch_tx = 12.288 MHz from the fraction, the I2S block's clocks
  ungated, its resets released.
**/
STATIC
VOID
DwHdmiQpAudioSetMclk (
  IN CONST DW_HDMI_QP_AUDIO_PORT  *Port,
  IN CONST DW_HDMI_QP_AUDIO_LINK  *Link
  )
{
  UINT32  Asserted0;
  UINT32  Asserted1;

  MmioWrite32 (
    Port->SrcReg,
    AUD_HIWORD (Port->SrcMask, (Link->SrcSel << Port->SrcSelShift) | (0 << Port->SrcDivShift))
    );
  MmioWrite32 (Port->FracReg, (Link->Num << 16) | Link->Den);
  MmioWrite32 (Port->MuxReg, AUD_HIWORD (0x3, AUD_MUX_FRAC));
  MmioWrite32 (Port->GateReg0, AUD_HIWORD (Port->Gates0, 0));
  if (Port->Gates1 != 0) {
    MmioWrite32 (Port->GateReg1, AUD_HIWORD (Port->Gates1, 0));
  }

  Asserted0 = DwHdmiQpAudioReleaseResets (Port->ResetReg0, Port->Resets0);
  Asserted1 = DwHdmiQpAudioReleaseResets (Port->ResetReg1, Port->Resets1);

  DEBUG ((DEBUG_INFO, "HdmiAudio: mclk_%a = %u Hz * %u / %u (%a), resets 0x%x/0x%x released\n",
          Port->I2sName, Link->Parent, Link->Num, Link->Den,
          (Link->SrcSel == AUD_SRC_SEL_AUPLL) ? "AUPLL" : "GPLL", Asserted0, Asserted1));
}

STATIC
VOID
DwHdmiQpAudioProgramController (
  IN UINT32                       Port,
  IN CONST DW_HDMI_QP_AUDIO_LINK  *Link
  )
{
  UINTN   Base;
  UINT32  Cts;
  UINT32  Val;
  UINT32  Cs4;

  Base = Link->Base;
  Cs4  = (FixedPcdGet8 (PcdHdmiAudioWordLength) == 24) ? AUD_CHSTATUS_CS4_24BIT : AUD_CHSTATUS_CS4_16BIT;

  //
  // DwHdmiQpSetup programs the PHY for Clock * 10 kbps, that is 8 bits per
  // component, so the TMDS character rate is the pixel clock.
  //
  Cts = (UINT32)DivU64x32 (
                  MultU64x32 ((UINT64)Link->ClockKhz * 1000U, AUD_ACR_N) + (128U * AUD_RATE_HZ) / 2,
                  128U * AUD_RATE_HZ
                  );

  // dw_hdmi_qp_audio_enable: audio data path out of software disable.
  Val = MmioRead32 (Base + GLOBAL_SWDISABLE);
  MmioWrite32 (Base + GLOBAL_SWDISABLE, Val & ~(UINT32)AVP_DATAPATH_PACKET_AUDIO_SWDISABLE);

  // dw_hdmi_qp_set_audio_interface
  MmioWrite32 (Base + GLOBAL_SWRESET_REQUEST, AVP_DATAPATH_PACKET_AUDIO_SWINIT_P);
  Val = MmioRead32 (Base + PKTSCHED_PKT_EN);
  MmioWrite32 (Base + PKTSCHED_PKT_EN, Val & ~(UINT32)AUD_PKT_ALL_AUDIO);
  MmioWrite32 (Base + AUDIO_INTERFACE_CONTROL0, AUDIO_FIFO_CLR_P);
  MmioWrite32 (Base + AUDIO_INTERFACE_CONFIG0, AUD_IF_CONFIG0_VALUE);

  // dw_hdmi_qp_set_sample_rate
  MmioWrite32 (Base + AUDPKT_ACR_CONTROL0, AUD_ACR_N);
  MmioWrite32 (Base + AUDPKT_ACR_CONTROL1, AUDPKT_ACR_CTS_OVR_VAL (Cts) | AUDPKT_ACR_CTS_OVR_EN);

  // dw_hdmi_qp_set_channel_status: the override registers before the enable.
  MmioWrite32 (Base + AUDPKT_CHSTATUS_OVR0, AUD_CHSTATUS_OVR0);
  MmioWrite32 (Base + AUDPKT_CHSTATUS_OVR1, (Cs4 << 8) | AUD_CHSTATUS_CS3_48K);
  MmioWrite32 (Base + AUDPKT_CONTROL0, AUDPKT_PBIT_FORCE_EN | AUDPKT_CHSTATUS_OVR_EN);

  // dw_hdmi_qp_bridge_write_audio_infoframe, without AMD.
  MmioWrite32 (Base + PKT_AUDI_CONTENTS0, AUD_AUDI_CONTENTS0);
  MmioWrite32 (Base + PKT_AUDI_CONTENTS1, AUD_AUDI_CONTENTS1);
  MmioWrite32 (Base + PKT_AUDI_CONTENTS2, AUD_AUDI_CONTENTS2);
  MmioWrite32 (Base + PKT_AUDI_CONTENTS3, AUD_AUDI_CONTENTS3);

  Val = MmioRead32 (Base + PKTSCHED_PKT_EN);
  MmioWrite32 (Base + PKTSCHED_PKT_EN, Val | PKTSCHED_ACR_TX_EN | PKTSCHED_AUDI_TX_EN);
  Val = MmioRead32 (Base + PKTSCHED_PKT_EN);
  MmioWrite32 (Base + PKTSCHED_PKT_EN, Val | PKTSCHED_AUDS_TX_EN);

  DEBUG ((DEBUG_INFO, "HdmiAudio: 48 kHz 2 ch %u-bit on HDMI%u %ux%u@%u, TMDS %u kHz, N %u CTS %u, PKT_EN 0x%x\n",
          (Cs4 == AUD_CHSTATUS_CS4_24BIT) ? 24 : 16, Port, Link->HDisplay, Link->VDisplay, Link->VRefresh,
          Link->ClockKhz, AUD_ACR_N, Cts, MmioRead32 (Base + PKTSCHED_PKT_EN)));
}

STATIC
VOID
EFIAPI
DwHdmiQpAudioOnExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINT32   Port;
  BOOLEAN  Any;

  Any = FALSE;
  for (Port = 0; Port < AUD_PORT_COUNT; Port++) {
    Any = Any || mAudioLink[Port].Valid;
  }

  if (!Any) {
    DEBUG ((DEBUG_INFO, "HdmiAudio: no audio-capable HDMI0 or HDMI1 link, preset skipped\n"));
    return;
  }

  if (mAudioOsType == ExitBootServicesOsLinux) {
    DEBUG ((DEBUG_INFO, "HdmiAudio: Linux programs HDMI audio itself, preset skipped\n"));
    return;
  }

  //
  // PD_VO1 again: nothing should have turned it off since connector enable,
  // and writing I2S clocks for a dead domain would publish an I2S device to
  // an OS that then aborts on it.
  //
  if ((MmioRead32 (AUD_PMU_REPAIR_STATUS) & AUD_PD_VO1_ON) == 0) {
    DEBUG ((DEBUG_WARN, "HdmiAudio: PD_VO1 off at ExitBootServices, preset skipped\n"));
    return;
  }

  for (Port = 0; Port < AUD_PORT_COUNT; Port++) {
    if (!mAudioLink[Port].Valid) {
      DEBUG ((DEBUG_INFO, "HdmiAudio: no audio-capable HDMI%u link, %a left alone\n",
              Port, mAudioPorts[Port].I2sName));
      continue;
    }

    //
    // The clock first: the controller is the I2S slave, and the mux
    // register (CLKSEL_CON142 for i2s5, CON146 for i2s6) is the marker
    // \_SB.I2S5._STA / \_SB.I2S6._STA test.
    //
    DwHdmiQpAudioSetMclk (&mAudioPorts[Port], &mAudioLink[Port]);
    DwHdmiQpAudioProgramController (Port, &mAudioLink[Port]);
  }
}

VOID
DwHdmiQpAudioInit (
  VOID
  )
{
  EFI_STATUS  Status;

  if (!FixedPcdGetBool (PcdHdmiAudioPreset) || (mAudioExitBootServicesEvent != NULL)) {
    return;
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  DwHdmiQpAudioOnExitBootServices,
                  NULL,
                  &gEfiEventExitBootServicesGuid,
                  &mAudioExitBootServicesEvent
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "HdmiAudio: cannot register for ExitBootServices: %r\n", Status));
  }
}
