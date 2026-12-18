/** @file
 *
 *  The 10.1 inch 800x1280 MIPI DSI screen LCKFB sells for the TaishanPi
 *  boards (LCSC C41409463: an ILI9881C panel and a Goodix GT911/GT9271
 *  touch controller on a second ribbon), on either DSI connector of the
 *  TaishanPi 4M.
 *
 *  The panel description (four lanes, RGB888, burst video mode, timing,
 *  init sequence) is the one of the vendor kernel overlay
 *  lckfb-tspi-4m-dsi0-c41409463 / -dsi1-c41409463 in armbian/linux-rockchip,
 *  byte for byte the same as the TaishanPi 3M's (Tspi3mDsiPanel.c in
 *  edk2-rk3576, which shows a picture with it).  The board wiring is the
 *  4M's, from the same overlays (the DSI1 one shows a picture on the vendor
 *  kernel; DSI0 is untested there):
 *
 *               DSI0                       DSI1
 *    reset      GPIO3_A6, active low       GPIO0_D3, active low
 *    backlight  PWM7 M3, GPIO4_C6 fn 11    PWM15 M2, GPIO1_C6 fn 11
 *    touch      I2C6 M3 (GPIO4_B1/B0)      I2C5 M2 (GPIO4_A6/A7)
 *    touch INT  GPIO3_C0                   GPIO4_B4
 *    touch RST  GPIO1_A7, active low       GPIO4_A2, active low
 *
 *  Backlight: pwms = <&pwmN 0 25000 0>, normal polarity.  The panel's
 *  supplies are the board's always-on 3.3 V and 1.8 V rails.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Protocol/RockchipDsiPanel.h>
#include <Protocol/I2cMaster.h>
#include <Protocol/RockchipI2cMasterProtocol.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/GpioLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/PWMLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

/*
 * panel-init-sequence of the overlay, unchanged: per command a DSI data type,
 * a delay in ms to wait afterwards, the payload length and the payload.
 */
STATIC UINT8  mTspi4mDsiInitSequence[] = {
  0x39, 0x00, 0x04, 0xFF, 0x98, 0x81, 0x03,
  0x15, 0x00, 0x02, 0x01, 0x00,
  0x15, 0x00, 0x02, 0x02, 0x00,
  0x15, 0x00, 0x02, 0x03, 0x53,
  0x15, 0x00, 0x02, 0x04, 0x53,
  0x15, 0x00, 0x02, 0x05, 0x13,
  0x15, 0x00, 0x02, 0x06, 0x04,
  0x15, 0x00, 0x02, 0x07, 0x02,
  0x15, 0x00, 0x02, 0x08, 0x02,
  0x15, 0x00, 0x02, 0x09, 0x00,
  0x15, 0x00, 0x02, 0x0A, 0x00,
  0x15, 0x00, 0x02, 0x0B, 0x00,
  0x15, 0x00, 0x02, 0x0C, 0x00,
  0x15, 0x00, 0x02, 0x0D, 0x00,
  0x15, 0x00, 0x02, 0x0E, 0x00,
  0x15, 0x00, 0x02, 0x0F, 0x00,
  0x15, 0x00, 0x02, 0x10, 0x00,
  0x15, 0x00, 0x02, 0x11, 0x00,
  0x15, 0x00, 0x02, 0x12, 0x00,
  0x15, 0x00, 0x02, 0x13, 0x00,
  0x15, 0x00, 0x02, 0x14, 0x00,
  0x15, 0x00, 0x02, 0x15, 0x00,
  0x15, 0x00, 0x02, 0x16, 0x00,
  0x15, 0x00, 0x02, 0x17, 0x00,
  0x15, 0x00, 0x02, 0x18, 0x00,
  0x15, 0x00, 0x02, 0x19, 0x00,
  0x15, 0x00, 0x02, 0x1A, 0x00,
  0x15, 0x00, 0x02, 0x1B, 0x00,
  0x15, 0x00, 0x02, 0x1C, 0x00,
  0x15, 0x00, 0x02, 0x1D, 0x00,
  0x15, 0x00, 0x02, 0x1E, 0xC0,
  0x15, 0x00, 0x02, 0x1F, 0x00,
  0x15, 0x00, 0x02, 0x20, 0x02,
  0x15, 0x00, 0x02, 0x21, 0x09,
  0x15, 0x00, 0x02, 0x22, 0x00,
  0x15, 0x00, 0x02, 0x23, 0x00,
  0x15, 0x00, 0x02, 0x24, 0x00,
  0x15, 0x00, 0x02, 0x25, 0x00,
  0x15, 0x00, 0x02, 0x26, 0x00,
  0x15, 0x00, 0x02, 0x27, 0x00,
  0x15, 0x00, 0x02, 0x28, 0x55,
  0x15, 0x00, 0x02, 0x29, 0x03,
  0x15, 0x00, 0x02, 0x2A, 0x00,
  0x15, 0x00, 0x02, 0x2B, 0x00,
  0x15, 0x00, 0x02, 0x2C, 0x00,
  0x15, 0x00, 0x02, 0x2D, 0x00,
  0x15, 0x00, 0x02, 0x2E, 0x00,
  0x15, 0x00, 0x02, 0x2F, 0x00,
  0x15, 0x00, 0x02, 0x30, 0x00,
  0x15, 0x00, 0x02, 0x31, 0x00,
  0x15, 0x00, 0x02, 0x32, 0x00,
  0x15, 0x00, 0x02, 0x33, 0x00,
  0x15, 0x00, 0x02, 0x34, 0x00,
  0x15, 0x00, 0x02, 0x35, 0x00,
  0x15, 0x00, 0x02, 0x36, 0x00,
  0x15, 0x00, 0x02, 0x37, 0x00,
  0x15, 0x00, 0x02, 0x38, 0x3C,
  0x15, 0x00, 0x02, 0x39, 0x00,
  0x15, 0x00, 0x02, 0x3A, 0x00,
  0x15, 0x00, 0x02, 0x3B, 0x00,
  0x15, 0x00, 0x02, 0x3C, 0x00,
  0x15, 0x00, 0x02, 0x3D, 0x00,
  0x15, 0x00, 0x02, 0x3E, 0x00,
  0x15, 0x00, 0x02, 0x3F, 0x00,
  0x15, 0x00, 0x02, 0x40, 0x00,
  0x15, 0x00, 0x02, 0x41, 0x00,
  0x15, 0x00, 0x02, 0x42, 0x00,
  0x15, 0x00, 0x02, 0x43, 0x00,
  0x15, 0x00, 0x02, 0x44, 0x00,
  0x15, 0x00, 0x02, 0x50, 0x01,
  0x15, 0x00, 0x02, 0x51, 0x23,
  0x15, 0x00, 0x02, 0x52, 0x45,
  0x15, 0x00, 0x02, 0x53, 0x67,
  0x15, 0x00, 0x02, 0x54, 0x89,
  0x15, 0x00, 0x02, 0x55, 0xAB,
  0x15, 0x00, 0x02, 0x56, 0x01,
  0x15, 0x00, 0x02, 0x57, 0x23,
  0x15, 0x00, 0x02, 0x58, 0x45,
  0x15, 0x00, 0x02, 0x59, 0x67,
  0x15, 0x00, 0x02, 0x5A, 0x89,
  0x15, 0x00, 0x02, 0x5B, 0xAB,
  0x15, 0x00, 0x02, 0x5C, 0xCD,
  0x15, 0x00, 0x02, 0x5D, 0xEF,
  0x15, 0x00, 0x02, 0x5E, 0x01,
  0x15, 0x00, 0x02, 0x5F, 0x0A,
  0x15, 0x00, 0x02, 0x60, 0x02,
  0x15, 0x00, 0x02, 0x61, 0x02,
  0x15, 0x00, 0x02, 0x62, 0x08,
  0x15, 0x00, 0x02, 0x63, 0x15,
  0x15, 0x00, 0x02, 0x64, 0x14,
  0x15, 0x00, 0x02, 0x65, 0x02,
  0x15, 0x00, 0x02, 0x66, 0x11,
  0x15, 0x00, 0x02, 0x67, 0x10,
  0x15, 0x00, 0x02, 0x68, 0x02,
  0x15, 0x00, 0x02, 0x69, 0x0F,
  0x15, 0x00, 0x02, 0x6A, 0x0E,
  0x15, 0x00, 0x02, 0x6B, 0x02,
  0x15, 0x00, 0x02, 0x6C, 0x0D,
  0x15, 0x00, 0x02, 0x6D, 0x0C,
  0x15, 0x00, 0x02, 0x6E, 0x06,
  0x15, 0x00, 0x02, 0x6F, 0x02,
  0x15, 0x00, 0x02, 0x70, 0x02,
  0x15, 0x00, 0x02, 0x71, 0x02,
  0x15, 0x00, 0x02, 0x72, 0x02,
  0x15, 0x00, 0x02, 0x73, 0x02,
  0x15, 0x00, 0x02, 0x74, 0x02,
  0x15, 0x00, 0x02, 0x75, 0x0A,
  0x15, 0x00, 0x02, 0x76, 0x02,
  0x15, 0x00, 0x02, 0x77, 0x02,
  0x15, 0x00, 0x02, 0x78, 0x06,
  0x15, 0x00, 0x02, 0x79, 0x15,
  0x15, 0x00, 0x02, 0x7A, 0x14,
  0x15, 0x00, 0x02, 0x7B, 0x02,
  0x15, 0x00, 0x02, 0x7C, 0x10,
  0x15, 0x00, 0x02, 0x7D, 0x11,
  0x15, 0x00, 0x02, 0x7E, 0x02,
  0x15, 0x00, 0x02, 0x7F, 0x0C,
  0x15, 0x00, 0x02, 0x80, 0x0D,
  0x15, 0x00, 0x02, 0x81, 0x02,
  0x15, 0x00, 0x02, 0x82, 0x0E,
  0x15, 0x00, 0x02, 0x83, 0x0F,
  0x15, 0x00, 0x02, 0x84, 0x08,
  0x15, 0x00, 0x02, 0x85, 0x02,
  0x15, 0x00, 0x02, 0x86, 0x02,
  0x15, 0x00, 0x02, 0x87, 0x02,
  0x15, 0x00, 0x02, 0x88, 0x02,
  0x15, 0x00, 0x02, 0x89, 0x02,
  0x15, 0x00, 0x02, 0x8A, 0x02,
  0x39, 0x00, 0x04, 0xFF, 0x98, 0x81, 0x04,
  0x15, 0x00, 0x02, 0x3B, 0xC0,
  0x15, 0x00, 0x02, 0x6C, 0x15,
  0x15, 0x00, 0x02, 0x6E, 0x30,
  0x15, 0x00, 0x02, 0x6F, 0x55,
  0x15, 0x00, 0x02, 0x3A, 0x24,
  0x15, 0x00, 0x02, 0x8D, 0x1F,
  0x15, 0x00, 0x02, 0x87, 0xBA,
  0x15, 0x00, 0x02, 0x26, 0x76,
  0x15, 0x00, 0x02, 0xB2, 0xD1,
  0x15, 0x00, 0x02, 0xB5, 0x07,
  0x15, 0x00, 0x02, 0x35, 0x1F,
  0x15, 0x00, 0x02, 0x88, 0x0B,
  0x15, 0x00, 0x02, 0x21, 0x09,
  0x39, 0x00, 0x04, 0xFF, 0x98, 0x81, 0x01,
  0x15, 0x00, 0x02, 0x22, 0x0A,
  0x15, 0x00, 0x02, 0x31, 0x09,
  0x15, 0x00, 0x02, 0x40, 0x33,
  0x15, 0x00, 0x02, 0x53, 0x37,
  0x15, 0x00, 0x02, 0x55, 0x38,
  0x15, 0x00, 0x02, 0x50, 0x95,
  0x15, 0x00, 0x02, 0x51, 0x95,
  0x15, 0x00, 0x02, 0x60, 0x30,
  0x15, 0x00, 0x02, 0xA0, 0x0F,
  0x15, 0x00, 0x02, 0xA1, 0x17,
  0x15, 0x00, 0x02, 0xA2, 0x22,
  0x15, 0x00, 0x02, 0xA3, 0x19,
  0x15, 0x00, 0x02, 0xA4, 0x15,
  0x15, 0x00, 0x02, 0xA5, 0x28,
  0x15, 0x00, 0x02, 0xA6, 0x1C,
  0x15, 0x00, 0x02, 0xA7, 0x1C,
  0x15, 0x00, 0x02, 0xA8, 0x78,
  0x15, 0x00, 0x02, 0xA9, 0x1C,
  0x15, 0x00, 0x02, 0xAA, 0x28,
  0x15, 0x00, 0x02, 0xAB, 0x69,
  0x15, 0x00, 0x02, 0xAC, 0x1A,
  0x15, 0x00, 0x02, 0xAD, 0x19,
  0x15, 0x00, 0x02, 0xAE, 0x4B,
  0x15, 0x00, 0x02, 0xAF, 0x22,
  0x15, 0x00, 0x02, 0xB0, 0x2A,
  0x15, 0x00, 0x02, 0xB1, 0x4B,
  0x15, 0x00, 0x02, 0xB2, 0x6B,
  0x15, 0x00, 0x02, 0xB3, 0x3F,
  0x15, 0x00, 0x02, 0xC0, 0x01,
  0x15, 0x00, 0x02, 0xC1, 0x17,
  0x15, 0x00, 0x02, 0xC2, 0x22,
  0x15, 0x00, 0x02, 0xC3, 0x19,
  0x15, 0x00, 0x02, 0xC4, 0x15,
  0x15, 0x00, 0x02, 0xC5, 0x28,
  0x15, 0x00, 0x02, 0xC6, 0x1C,
  0x15, 0x00, 0x02, 0xC7, 0x1D,
  0x15, 0x00, 0x02, 0xC8, 0x78,
  0x15, 0x00, 0x02, 0xC9, 0x1C,
  0x15, 0x00, 0x02, 0xCA, 0x28,
  0x15, 0x00, 0x02, 0xCB, 0x69,
  0x15, 0x00, 0x02, 0xCC, 0x1A,
  0x15, 0x00, 0x02, 0xCD, 0x19,
  0x15, 0x00, 0x02, 0xCE, 0x4B,
  0x15, 0x00, 0x02, 0xCF, 0x22,
  0x15, 0x00, 0x02, 0xD0, 0x2A,
  0x15, 0x00, 0x02, 0xD1, 0x4B,
  0x15, 0x00, 0x02, 0xD2, 0x6B,
  0x15, 0x00, 0x02, 0xD3, 0x3F,
  0x39, 0x00, 0x04, 0xFF, 0x98, 0x81, 0x00,
  0x05, 0x78, 0x01, 0x11,
  0x05, 0x14, 0x01, 0x29,
};
typedef struct {
  UINT8    Bank;
  UINT8    Pin;
} TSPI4M_GPIO;

typedef struct {
  ROCKCHIP_DSI_PANEL_PROTOCOL    Panel;       // first: the protocol's address is ours
  TSPI4M_GPIO                    Reset;
  TSPI4M_GPIO                    BacklightPin;
  UINT8                          BacklightFunction;
  UINT8                          PwmController;
  UINT8                          PwmChannel;
  UINT32                         PwmRegisters;  // the channel's PERIOD/DUTY/CTRL, for the OS
  UINT8                          TouchBus;
  TSPI4M_GPIO                    TouchInt;
  TSPI4M_GPIO                    TouchReset;
} TSPI4M_DSI_SCREEN;

#define BACKLIGHT_PERIOD_NS  25000
#define BACKLIGHT_PERCENT    80             // the overlay's default level, 200 of 255

/*
 * PWMLib counts in 24 MHz cycles, but CLK_PWM1..3 come out of reset on
 * their 100 MHz parent.  Move the backlight's controller to xin24m and
 * ungate it (mainline clk-rk3588.c: CLK_PWM1 CLKSEL_CON59 [13:12], gates
 * 15.3/15.4; CLK_PWM3 CLKSEL_CON60 [1:0], gates 15.9/15.10; mux value 2 is
 * xin24m).  Both are hiword-mask registers; nothing else on the board uses
 * these two controllers.
 */
#define TSPI4M_CRU             0xFD7C0000UL
#define TSPI4M_CRU_CLKSEL(x)   (TSPI4M_CRU + 0x300 + (x) * 4)
#define TSPI4M_CRU_CLKGATE(x)  (TSPI4M_CRU + 0x800 + (x) * 4)

STATIC
VOID
Tspi4mPwmClock24M (
  IN UINT8  Controller
  )
{
  switch (Controller) {
    case PWM_CONTROLLER1:
      MmioWrite32 (TSPI4M_CRU_CLKSEL (59), (0x3U << (12 + 16)) | (2U << 12));
      MmioWrite32 (TSPI4M_CRU_CLKGATE (15), (BIT3 | BIT4) << 16);
      break;
    case PWM_CONTROLLER3:
      MmioWrite32 (TSPI4M_CRU_CLKSEL (60), (0x3U << 16) | 2U);
      MmioWrite32 (TSPI4M_CRU_CLKGATE (15), (BIT9 | BIT10) << 16);
      break;
    default:
      break;
  }
}

/*
 * reset-gpios active low, prepare-delay-ms 20, reset-delay-ms 30.  The
 * 120 ms after release is the ILI9881C's own figure for a reset from
 * sleep-out; the overlay's init-delay-ms 10 is enough for Linux because its
 * panel driver starts later.  DwMipiDsi2Lib sends the init sequence after
 * this returns, while the host is still in command mode.
 *
 * The backlight goes on here, before the video stream starts, as on the
 * TaishanPi 3M: the panel shows black until it gets its first frame.
 */
STATIC
EFI_STATUS
EFIAPI
Tspi4mDsiPanelPrepare (
  IN ROCKCHIP_DSI_PANEL_PROTOCOL  *This
  )
{
  TSPI4M_DSI_SCREEN  *Screen;
  PWM_DATA           Pwm;

  Screen = BASE_CR (This, TSPI4M_DSI_SCREEN, Panel);

  GpioPinSetFunction (Screen->Reset.Bank, Screen->Reset.Pin, 0);
  GpioPinWrite (Screen->Reset.Bank, Screen->Reset.Pin, TRUE);
  GpioPinSetDirection (Screen->Reset.Bank, Screen->Reset.Pin, GPIO_PIN_OUTPUT);
  MicroSecondDelay (20 * 1000);
  GpioPinWrite (Screen->Reset.Bank, Screen->Reset.Pin, FALSE);
  MicroSecondDelay (30 * 1000);
  GpioPinWrite (Screen->Reset.Bank, Screen->Reset.Pin, TRUE);
  MicroSecondDelay (120 * 1000);

  Tspi4mPwmClock24M (Screen->PwmController);
  GpioPinSetFunction (Screen->BacklightPin.Bank, Screen->BacklightPin.Pin, Screen->BacklightFunction);

  Pwm.ControllerID = Screen->PwmController;
  Pwm.ChannelID    = Screen->PwmChannel;
  Pwm.PeriodNs     = BACKLIGHT_PERIOD_NS;
  Pwm.DutyNs       = (BACKLIGHT_PERIOD_NS / 100) * BACKLIGHT_PERCENT;
  Pwm.Polarity     = FALSE;
  RkPwmSetConfig (&Pwm);
  RkPwmEnable (&Pwm);

  This->BacklightPwm     = Screen->PwmRegisters;
  This->BacklightPercent = BACKLIGHT_PERCENT;

  DEBUG ((
    DEBUG_INFO,
    "Tspi4mDsiPanel: DSI%u panel reset released, backlight PWM%u ch%u at %u%%\n",
    This->DsiId,
    Screen->PwmController,
    Screen->PwmChannel,
    BACKLIGHT_PERCENT
    ));

  return EFI_SUCCESS;
}

/*
 * Is the screen attached?  The panel cannot be asked, but its touch
 * controller can: a Goodix GT911 or GT9271 whose product ID register
 * (0x8140, ASCII digits such as "911" or "9271") answers when the touch
 * ribbon is plugged in.  Armbian's lckfb-tspi-4m-screen script detects the
 * screen the same way, at 0x5d or 0x14.
 *
 * The chip takes its address from the INT level when it leaves reset, and
 * nothing has reset it before this.  So reset it the way the Linux goodix
 * driver does for 0x5d: RST and INT low, RST released with INT still low,
 * INT held low 50 ms more, then INT an input with its pull-up (the
 * controller only ever drives it low).  0x14 is asked as well, in case the
 * reset line is not wired the way the overlay says.
 *
 * The touch ribbon is separate from the display ribbon: a touch controller
 * that answers says the screen is there, not that its DSI cable is seated.
 *
 * I2cDxe installs one EFI_I2C_MASTER_PROTOCOL per bus listed in
 * PcdI2cSlaveBuses, from its entry point, long before EndOfDxe when this
 * runs.  The same handle carries ROCKCHIP_I2C_MASTER_PROTOCOL with the bus
 * number.  (The bus number is also in the handle's vendor device path, but
 * after the 20-byte VENDOR_DEVICE_PATH comes an 8-byte aligned UINTN, at
 * offset 24 of an unpacked I2C_DEVICE_PATH: reading it at offset 20, as the
 * first version of this file did, never matched, and no screen was found.)
 */
typedef struct {
  UINTN                OperationCount;
  EFI_I2C_OPERATION    Operation[2];
} TSPI4M_I2C_READ_PACKET;

STATIC
EFI_I2C_MASTER_PROTOCOL *
Tspi4mI2cMaster (
  IN UINT8  Bus
  )
{
  EFI_STATUS                    Status;
  EFI_HANDLE                    *Handles;
  UINTN                         Count;
  UINTN                         Index;
  ROCKCHIP_I2C_MASTER_PROTOCOL  *RkMaster;
  EFI_I2C_MASTER_PROTOCOL       *Master;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gRockchipI2cMasterProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "Tspi4mDsiPanel: no Rockchip I2C masters at all: %r\n", Status));
    return NULL;
  }

  Master = NULL;
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gRockchipI2cMasterProtocolGuid, (VOID **)&RkMaster);
    if (EFI_ERROR (Status) || (RkMaster->Bus != Bus)) {
      continue;
    }

    Status = gBS->HandleProtocol (Handles[Index], &gEfiI2cMasterProtocolGuid, (VOID **)&Master);
    if (EFI_ERROR (Status)) {
      Master = NULL;
    }

    break;
  }

  gBS->FreePool (Handles);
  return Master;
}

STATIC
EFI_STATUS
Tspi4mTouchReadId (
  IN  EFI_I2C_MASTER_PROTOCOL  *Master,
  IN  UINTN                    Address,
  OUT UINT8                    *Id,
  IN  UINT32                   Length
  )
{
  EFI_STATUS              Status;
  TSPI4M_I2C_READ_PACKET  Packet;
  UINT8                   Reg[2];

  Reg[0] = 0x81;
  Reg[1] = 0x40;

  Packet.OperationCount             = 2;
  Packet.Operation[0].Flags         = 0;
  Packet.Operation[0].LengthInBytes = sizeof (Reg);
  Packet.Operation[0].Buffer        = Reg;
  Packet.Operation[1].Flags         = I2C_FLAG_READ;
  Packet.Operation[1].LengthInBytes = Length;
  Packet.Operation[1].Buffer        = Id;

  Status = Master->StartRequest (Master, Address, (EFI_I2C_REQUEST_PACKET *)&Packet, NULL, NULL);
  if (!EFI_ERROR (Status) && (Packet.Operation[1].LengthInBytes != Length)) {
    Status = EFI_DEVICE_ERROR;            // the driver stores what it really moved
  }

  return Status;
}

STATIC
VOID
Tspi4mTouchReset (
  IN TSPI4M_DSI_SCREEN  *Screen
  )
{
  GpioPinSetFunction (Screen->TouchReset.Bank, Screen->TouchReset.Pin, 0);
  GpioPinSetFunction (Screen->TouchInt.Bank, Screen->TouchInt.Pin, 0);

  GpioPinWrite (Screen->TouchReset.Bank, Screen->TouchReset.Pin, FALSE);
  GpioPinSetDirection (Screen->TouchReset.Bank, Screen->TouchReset.Pin, GPIO_PIN_OUTPUT);
  GpioPinWrite (Screen->TouchInt.Bank, Screen->TouchInt.Pin, FALSE);
  GpioPinSetDirection (Screen->TouchInt.Bank, Screen->TouchInt.Pin, GPIO_PIN_OUTPUT);
  MicroSecondDelay (20 * 1000);

  GpioPinWrite (Screen->TouchReset.Bank, Screen->TouchReset.Pin, TRUE);
  MicroSecondDelay ((6 + 50) * 1000);     // T4 > 5 ms, then INT low 50 ms

  GpioPinSetPull (Screen->TouchInt.Bank, Screen->TouchInt.Pin, GPIO_PIN_PULL_UP);
  GpioPinSetDirection (Screen->TouchInt.Bank, Screen->TouchInt.Pin, GPIO_PIN_INPUT);
  MicroSecondDelay (10 * 1000);
}

STATIC
EFI_STATUS
Tspi4mDsiPanelProbe (
  IN ROCKCHIP_DSI_PANEL_PROTOCOL  *This,
  IN TSPI4M_DSI_SCREEN            *Screen
  );

/*
 * PcdDsiPanelForcePresent (bit 0 DSI0, bit 1 DSI1) makes a connector count
 * as having a screen whatever the probe says, so the DSI link and the panel
 * can be tested on their own.  The probe still runs and logs its answer.
 */
STATIC
EFI_STATUS
EFIAPI
Tspi4mDsiPanelDetect (
  IN ROCKCHIP_DSI_PANEL_PROTOCOL  *This
  )
{
  TSPI4M_DSI_SCREEN  *Screen;
  EFI_STATUS         Status;

  Screen = BASE_CR (This, TSPI4M_DSI_SCREEN, Panel);

  Status = Tspi4mDsiPanelProbe (This, Screen);
  if (EFI_ERROR (Status) && ((FixedPcdGet8 (PcdDsiPanelForcePresent) & (1U << This->DsiId)) != 0)) {
    DEBUG ((
      DEBUG_WARN,
      "Tspi4mDsiPanel: DSI%u screen not detected (%r), but PcdDsiPanelForcePresent says it is there\n",
      This->DsiId,
      Status
      ));
    return EFI_SUCCESS;
  }

  return Status;
}

/*
 * The touch probe itself: EFI_SUCCESS when a Goodix controller answered on
 * the connector's touch bus.
 */
STATIC
EFI_STATUS
Tspi4mDsiPanelProbe (
  IN ROCKCHIP_DSI_PANEL_PROTOCOL  *This,
  IN TSPI4M_DSI_SCREEN            *Screen
  )
{
  STATIC CONST UINT8       Addresses[] = { 0x5d, 0x14 };
  EFI_I2C_MASTER_PROTOCOL  *Master;
  EFI_STATUS               Status;
  UINTN                    Frequency;
  UINTN                    Index;
  UINT8                    Id[4];

  Master = Tspi4mI2cMaster (Screen->TouchBus);
  if (Master == NULL) {
    DEBUG ((
      DEBUG_WARN,
      "Tspi4mDsiPanel: no I2C%u master, cannot look for a screen on DSI%u\n",
      Screen->TouchBus,
      This->DsiId
      ));
    return EFI_NOT_FOUND;
  }

  Tspi4mTouchReset (Screen);

  Frequency = 100000;
  Master->SetBusFrequency (Master, &Frequency);

  for (Index = 0; Index < ARRAY_SIZE (Addresses); Index++) {
    ZeroMem (Id, sizeof (Id));
    Status = Tspi4mTouchReadId (Master, Addresses[Index], Id, sizeof (Id));
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_INFO,
        "Tspi4mDsiPanel: DSI%u touch I2C%u 0x%02x: %r\n",
        This->DsiId,
        Screen->TouchBus,
        Addresses[Index],
        Status
        ));
      continue;
    }

    //
    // A Goodix ID is ASCII digits ("911" and a NUL, "9271").  Anything
    // else is a bus that returned without talking to the chip.
    //
    if ((Id[0] < '0') || (Id[0] > '9') || (Id[1] < '0') || (Id[1] > '9')) {
      DEBUG ((
        DEBUG_INFO,
        "Tspi4mDsiPanel: DSI%u touch I2C%u 0x%02x answered %02x %02x %02x %02x, not a Goodix ID\n",
        This->DsiId,
        Screen->TouchBus,
        Addresses[Index],
        Id[0],
        Id[1],
        Id[2],
        Id[3]
        ));
      continue;
    }

    This->TouchI2cBus     = Screen->TouchBus;
    This->TouchI2cAddress = Addresses[Index];

    DEBUG ((
      DEBUG_INFO,
      "Tspi4mDsiPanel: DSI%u touch I2C%u 0x%02x ID \"%c%c%c%c\": screen attached\n",
      This->DsiId,
      Screen->TouchBus,
      Addresses[Index],
      Id[0],
      Id[1],
      Id[2] ? Id[2] : ' ',
      Id[3] ? Id[3] : ' '
      ));
    return EFI_SUCCESS;
  }

  DEBUG ((DEBUG_INFO, "Tspi4mDsiPanel: no touch controller on I2C%u: no screen on DSI%u\n", Screen->TouchBus, This->DsiId));
  return EFI_NOT_FOUND;
}

#define TSPI4M_DSI_PANEL(Id)                                          \
  {                                                                   \
    .DsiId       = (Id),                                              \
    .DsiLaneRate = 0,                     /* the host works it out */ \
    .DsiLanes    = 4,                                                 \
    .DsiFlags    = MIPI_DSI_MODE_VIDEO |                              \
                   MIPI_DSI_MODE_VIDEO_BURST |                        \
                   MIPI_DSI_MODE_LPM |                                \
                   MIPI_DSI_MODE_EOT_PACKET, /* no EoT packet */      \
    .DsiFormat   = MIPI_DSI_FMT_RGB888,                               \
    .InitSequence       = mTspi4mDsiInitSequence,                     \
    .InitSequenceLength = ARRAY_SIZE (mTspi4mDsiInitSequence),        \
    .NativeMode  = {                                                  \
      .OscFreq     = 71000,                                           \
      .HActive     = 800,                                             \
      .HFrontPorch = 52,                                              \
      .HSync       = 8,                                               \
      .HBackPorch  = 48,                                              \
      .HSyncActive = 0,                                               \
      .VActive     = 1280,                                            \
      .VFrontPorch = 15,                                              \
      .VSync       = 6,                                               \
      .VBackPorch  = 16,                                              \
      .VSyncActive = 0,                                               \
    },                                                                \
    .Prepare     = Tspi4mDsiPanelPrepare,                             \
    .Detect      = Tspi4mDsiPanelDetect,                              \
    /* overlay: rotation = <270>, landscape is the panel's left side up */ \
    .Rotation    = 270,                                               \
  }

STATIC TSPI4M_DSI_SCREEN  mTspi4mDsiScreens[] = {
  {
    .Panel             = TSPI4M_DSI_PANEL (0),
    .Reset             = { 3, GPIO_PIN_PA6 },
    .BacklightPin      = { 4, GPIO_PIN_PC6 },     // pwm7_ir_m3
    .BacklightFunction = 11,
    .PwmController     = PWM_CONTROLLER1,         // pwm@febd0030 = PWM7
    .PwmChannel        = PWM_CHANNEL3,
    .PwmRegisters      = 0xFEBD0030,
    .TouchBus          = 6,
    .TouchInt          = { 3, GPIO_PIN_PC0 },
    .TouchReset        = { 1, GPIO_PIN_PA7 },
  },
  {
    .Panel             = TSPI4M_DSI_PANEL (1),
    .Reset             = { 0, GPIO_PIN_PD3 },
    .BacklightPin      = { 1, GPIO_PIN_PC6 },     // pwm15_ir_m2
    .BacklightFunction = 11,
    .PwmController     = PWM_CONTROLLER3,         // pwm@febf0030 = PWM15
    .PwmChannel        = PWM_CHANNEL3,
    .PwmRegisters      = 0xFEBF0030,
    .TouchBus          = 5,
    .TouchInt          = { 4, GPIO_PIN_PB4 },
    .TouchReset        = { 4, GPIO_PIN_PA2 },
  },
};

/*
 * One panel protocol per DSI connector; DwMipiDsi2Lib turns each into a
 * connector (MIPI0, MIPI1) when PcdDisplayConnectors lists it, and the
 * display driver lights the first one in the connector order whose Detect
 * finds a screen.
 */
VOID
EFIAPI
AttachTspi4mDsiPanels (
  VOID
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;
  UINTN       Index;

  for (Index = 0; Index < ARRAY_SIZE (mTspi4mDsiScreens); Index++) {
    Handle = NULL;
    Status = gBS->InstallMultipleProtocolInterfaces (
                    &Handle,
                    &gRockchipDsiPanelProtocolGuid,
                    &mTspi4mDsiScreens[Index].Panel,
                    NULL
                    );
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Tspi4mDsiPanel: DSI%u panel not installed: %r\n", Index, Status));
    }
  }
}
