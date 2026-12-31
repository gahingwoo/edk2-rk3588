/** @file
 *
 *  Switch on an SDIO Wi-Fi module and its host controller for an OS that
 *  has no pin, clock, power-domain or power-sequence driver (Windows,
 *  woa-rockchip drivers/sd/dwcmshc and drivers/net/bcmwlsdio).
 *
 *  Runs once, at the first ReadyToBoot, only when the board sets
 *  PcdAcpiSdioWifiSupported, "SDIO Wi-Fi (experimental)" is enabled in setup
 *  (PcdAcpiSdioWifi) and the firmware hands the OS ACPI tables.  With any of
 *  those missing nothing in here touches the hardware, and AcpiPlatformDxe
 *  does not install the controller's SSDT (SdioWifi.asl) either.
 *
 *  NOT RUN ON A BOARD.
 *
 *  Taken from mainline Linux:
 *
 *    rk3588s-orangepi-5-pro.dts: &sdio on sdiom1_pins, the AP6256 module
 *      (BCM43456), sdio_pwrseq (mmc-pwrseq-simple): ext_clock from the
 *      HYM8563, reset-gpios GPIO0 PD0 active low (so high is on, the
 *      module's WL_REG_ON; pull-down), 200 ms after it; host-wake GPIO0
 *      PA0 (pull-down).  This is the wiring of the only board that sets the
 *      PCD.  A second one with other pins needs them as PCDs first.
 *    rk3588-base-pinctrl.dtsi: sdiom1_pins, all function 2: D0 to D3 GPIO3
 *      PA0 to PA3 and CMD PA4 with pull-ups, CLK PA5 without a pull
 *    pinctrl-rockchip.c, rk3588_p_regs: pulls of GPIO3 A at VCCIO3_5_IOC
 *      0x130, of GPIO0 A at PMU1_IOC 0x20, of GPIO0 D at PMU2_IOC 0x30;
 *      0 none, 1 down, 3 up (PULL_TYPE_IO_1V8_ONLY)
 *    clk-rk3588.c
 *      CLKSEL_CON(172) [1:0] hclk_sdio_root mux, left as it is,
 *                      [9:8] cclk_src_sdio mux (gpll cpll xin24m),
 *                      [7:2] div - 1
 *      CLKGATE_CON(75) bit 0 hclk_sdio_root, 1 hclk_sdio_pre, 2 hclk_sdio,
 *                      3 cclk_src_sdio
 *      CLKGATE_CON(31) bit 0 hclk_nvm_root, 2 hclk_nvm, the parents that
 *                      hclk_sdio_pre and PD_SDIO name
 *    rst-rk3588.c: SOFTRST_CON(75) bit 1 SRST_H_SDIO_BIU, 2 SRST_H_SDIO,
 *                  3 SRST_SDIO
 *    pm-domains.c, rk3588_pm_domains[] and rk3588_pmu: PD_SDIO has power
 *      bit 10 in the second PWR and MEM_PWR register, memory and chain
 *      status bit 2 in the second register of each, repair status bit 24,
 *      idle request bit 3 in the second REQ register, acknowledge and idle
 *      bit 19.  No domain above it and no supply.
 *      Powered in rockchip_pd_power()'s order, as Venc.c does.
 *    rtc-hym8563.c: CLKOUT is register 0x0D, bit 7 enables it, [1:0] = 0 is
 *      32.768 kHz
 *
 *  The card clock starts at 24 MHz from xin24m; the OS driver sets its own.
 *  GpioPinSetPull () is not used for GPIO0: for PB5 and up it writes at an
 *  offset from the PMU1_IOC register, not at the PMU2_IOC one.
 *
 *  Linux with a device tree gets all of it back as it was (SdioWifiRestore,
 *  from OsHandover.c).
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/I2cMaster.h>
#include <Protocol/RockchipI2cMasterProtocol.h>
#include <Soc.h>
#include <VarStoreData.h>

#include "RK3588DxeFormSetGuid.h"
#include "SdioWifi.h"
#include "Vdec.h"

/* rk3588_pmu in pm-domains.c, PMU at 0xfd8d8000; +4: PD_SDIO's half. */
#define PMU_REQ            (SYS_PMU_BASE + 0x10C + 4)
#define PMU_ACK            (SYS_PMU_BASE + 0x118)
#define PMU_IDLE           (SYS_PMU_BASE + 0x120)
#define PMU_PWR            (SYS_PMU_BASE + 0x14C + 4)
#define PMU_MEM_PWR        (SYS_PMU_BASE + 0x1A0 + 4)
#define PMU_CHAIN_STATUS   (SYS_PMU_BASE + 0x1F0 + 4)
#define PMU_MEM_STATUS     (SYS_PMU_BASE + 0x1F8 + 4)
#define PMU_REPAIR_STATUS  (SYS_PMU_BASE + 0x290)

#define SDIO_PWR     BIT10                   /* PWR and MEM_PWR */
#define SDIO_MEM     BIT2                    /* MEM_STATUS (1 = off), CHAIN_STATUS (1 = on) */
#define SDIO_REPAIR  BIT24                   /* REPAIR_STATUS: 1 = on */
#define SDIO_REQ     BIT3                    /* REQ */
#define SDIO_IDLE    BIT19                   /* ACK and IDLE */

#define CRU_CLKSEL(n)   (CRU_BASE + 0x300 + (n) * 4)
#define CRU_GATE(n)     (CRU_BASE + 0x800 + (n) * 4)
#define CRU_SOFTRST(n)  (CRU_BASE + 0xA00 + (n) * 4)

#define CCLK_MASK    0x03FCU                 /* CLKSEL_CON(172): cclk_src_sdio */
#define CCLK_XIN24M  (2U << 8)
#define SDIO_GATES   0x000FU                 /* CLKGATE_CON(75) */
#define NVM_GATES    0x0005U                 /* CLKGATE_CON(31) */
#define SDIO_RESETS  0x000EU                 /* SOFTRST_CON(75) */

/* pinctrl-rockchip.c, RK3588 */
#define IOC_PMU1      0xFD5F0000U
#define IOC_PMU2      0xFD5F4000U
#define IOC_BUS       0xFD5F8000U
#define IOC_VCCIO3_5  0xFD5FA000U

#define IOMUX_GPIO3A_L       (IOC_BUS + 0x60)        /* PA0 to PA3 */
#define IOMUX_GPIO3A_H       (IOC_BUS + 0x64)        /* PA4 and up */
#define PULL_GPIO3A          (IOC_VCCIO3_5 + 0x130)
#define IOMUX_GPIO0A_L       (IOC_PMU1 + 0x00)       /* PA0 to PA3 */
#define PULL_GPIO0A          (IOC_PMU1 + 0x20)
#define IOMUX_GPIO0D_L_PMU2  (IOC_PMU2 + 0x0C)       /* PD0 to PD3 */
#define IOMUX_GPIO0D_L_BUS   (IOC_BUS + 0x18)        /* for functions above 7 */
#define PULL_GPIO0D          (IOC_PMU2 + 0x30)

/* GPIO0, the v2 controller: a write mask in the high half */
#define GPIO0_DR_H   (0xFD8A0000U + 0x04)
#define GPIO0_DDR_L  (0xFD8A0000U + 0x08)
#define GPIO0_DDR_H  (0xFD8A0000U + 0x0C)
#define REG_ON       BIT8                    /* PD0 in the upper 16 pins */
#define HOST_WAKE    BIT0                    /* PA0 in the lower 16 */

#define REG_ON_DELAY_US  200000              /* post-power-on-delay-ms */

#define SDIO_BASE    0xFE2D0000UL
#define SDIO_STATUS  0x48                    /* dw_mmc.h: SDMMC_STATUS, SDMMC_VERID */
#define SDIO_VERID   0x6C

#define RTC_ADDRESS       0x51
#define RTC_CLKOUT        0x0D
#define RTC_CLKOUT_32768  0x80

#define POLL_TIMEOUT_US  10000

typedef struct {
  UINTN                OperationCount;
  EFI_I2C_OPERATION    Operation[2];
} RTC_READ_PACKET;

typedef struct {
  UINT32    Address;
  UINT32    Mask;                            /* the bits SdioWifiPowerOn () writes */
} SDIO_WIFI_REGISTER;

/* All with a write mask in the high half.  In the order they are put back,
 * after WL_REG_ON is low and PD_SDIO as it was. */
STATIC CONST SDIO_WIFI_REGISTER  mRegisters[] = {
  { CRU_SOFTRST (75),    SDIO_RESETS },
  { CRU_GATE (75),       SDIO_GATES  },
  { CRU_GATE (31),       NVM_GATES   },
  { CRU_CLKSEL (172),    CCLK_MASK   },
  { IOMUX_GPIO3A_L,      0xFFFF      },
  { IOMUX_GPIO3A_H,      0x00FF      },
  { PULL_GPIO3A,         0x0FFF      },
  { IOMUX_GPIO0A_L,      0x000F      },
  { PULL_GPIO0A,         0x0003      },
  { GPIO0_DDR_L,         HOST_WAKE   },
  { GPIO0_DR_H,          REG_ON      },
  { GPIO0_DDR_H,         REG_ON      },
  { PULL_GPIO0D,         0x0003      },
  { IOMUX_GPIO0D_L_PMU2, 0x000F      },
  { IOMUX_GPIO0D_L_BUS,  0x000F      },
};

STATIC BOOLEAN                  mChanged;
STATIC UINT32                   mRegistersBefore[ARRAY_SIZE (mRegisters)];
STATIC BOOLEAN                  mOnBefore;
STATIC BOOLEAN                  mIdleBefore;
STATIC BOOLEAN                  mAskedBefore;
STATIC EFI_I2C_MASTER_PROTOCOL  *mRtcBus;    /* set once CLKOUT was changed */
STATIC UINT8                    mClkoutBefore;

/* Value into the bits of Mask, with the write mask. */
STATIC
VOID
MaskedWrite (
  IN UINT32  Address,
  IN UINT32  Mask,
  IN UINT32  Value
  )
{
  MmioWrite32 (Address, (Mask << 16) | Value);
}

STATIC
BOOLEAN
PollBits (
  IN UINTN   Address,
  IN UINT32  Mask,
  IN UINT32  Want
  )
{
  UINTN  Elapsed;

  for (Elapsed = 0; Elapsed < POLL_TIMEOUT_US; Elapsed++) {
    if ((MmioRead32 (Address) & Mask) == Want) {
      return TRUE;
    }

    MicroSecondDelay (1);
  }

  return FALSE;
}

VOID
EFIAPI
SetupSdioWifiVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  if (!FixedPcdGetBool (PcdAcpiSdioWifiSupported)) {
    return;
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (
                  L"AcpiSdioWifi",
                  &gRK3588DxeFormSetGuid,
                  NULL,
                  &Size,
                  &Var8
                  );
  if (SettingDefaultChanged (L"AcpiSdioWifiDefault", FixedPcdGet8 (PcdAcpiSdioWifiDefault)) ||
      EFI_ERROR (Status) || (Var8 > 1))
  {
    Status = PcdSet8S (PcdAcpiSdioWifi, FixedPcdGet8 (PcdAcpiSdioWifiDefault));
    ASSERT_EFI_ERROR (Status);
  }
}

/* ------------------------------------------------------ the 32 kHz clock */

STATIC
EFI_I2C_MASTER_PROTOCOL *
RtcFindBus (
  VOID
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
    return NULL;
  }

  Master = NULL;
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gRockchipI2cMasterProtocolGuid, (VOID **)&RkMaster);
    if (EFI_ERROR (Status) || (RkMaster->Bus != FixedPcdGet8 (PcdRtc8563Bus))) {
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
RtcReadClkout (
  IN  EFI_I2C_MASTER_PROTOCOL  *Master,
  OUT UINT8                    *Value
  )
{
  RTC_READ_PACKET  Packet;
  UINT8            Reg;

  Reg = RTC_CLKOUT;

  Packet.OperationCount             = 2;
  Packet.Operation[0].Flags         = 0;
  Packet.Operation[0].LengthInBytes = sizeof (Reg);
  Packet.Operation[0].Buffer        = &Reg;
  Packet.Operation[1].Flags         = I2C_FLAG_READ;
  Packet.Operation[1].LengthInBytes = sizeof (*Value);
  Packet.Operation[1].Buffer        = Value;

  return Master->StartRequest (Master, RTC_ADDRESS, (EFI_I2C_REQUEST_PACKET *)&Packet, NULL, NULL);
}

STATIC
EFI_STATUS
RtcWriteClkout (
  IN EFI_I2C_MASTER_PROTOCOL  *Master,
  IN UINT8                    Value
  )
{
  EFI_I2C_REQUEST_PACKET  Packet;
  UINT8                   Data[2];

  Data[0] = RTC_CLKOUT;
  Data[1] = Value;

  Packet.OperationCount             = 1;
  Packet.Operation[0].Flags         = 0;
  Packet.Operation[0].LengthInBytes = sizeof (Data);
  Packet.Operation[0].Buffer        = Data;

  return Master->StartRequest (Master, RTC_ADDRESS, &Packet, NULL, NULL);
}

STATIC
VOID
RtcClkoutOn (
  VOID
  )
{
  EFI_STATUS               Status;
  EFI_I2C_MASTER_PROTOCOL  *Master;
  UINT8                    Now;

  Master = RtcFindBus ();
  if (Master == NULL) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: no I2C%u, 32 kHz clock left as it is\n", FixedPcdGet8 (PcdRtc8563Bus)));
    return;
  }

  Status = RtcReadClkout (Master, &mClkoutBefore);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: the RTC does not answer (%r), 32 kHz clock left as it is\n", Status));
    return;
  }

  Now = mClkoutBefore;
  if ((mClkoutBefore & 0x83) != RTC_CLKOUT_32768) {
    mRtcBus = Master;
    Status  = RtcWriteClkout (Master, RTC_CLKOUT_32768);
    if (!EFI_ERROR (Status)) {
      Status = RtcReadClkout (Master, &Now);
    }
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: SDIO Wi-Fi: RTC CLKOUT was 0x%02x, is 0x%02x (%r)\n",
    mClkoutBefore,
    Now,
    Status
    ));
}

/* --------------------------------------------------------------- PD_SDIO */

/* rockchip_pmu_set_idle_request(). */
STATIC
BOOLEAN
SdioIdle (
  IN BOOLEAN  Idle
  )
{
  UINT32  Want;

  Want = Idle ? SDIO_IDLE : 0;
  MaskedWrite (PMU_REQ, SDIO_REQ, Idle ? SDIO_REQ : 0);
  if (PollBits (PMU_ACK, SDIO_IDLE, Want) && PollBits (PMU_IDLE, SDIO_IDLE, Want)) {
    return TRUE;
  }

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: SDIO Wi-Fi: PD_SDIO's bus did not %a idle (ACK=0x%08x IDLE=0x%08x)\n",
    Idle ? "go" : "leave",
    MmioRead32 (PMU_ACK),
    MmioRead32 (PMU_IDLE)
    ));
  return FALSE;
}

/* rockchip_pmu_domain_mem_reset(). */
STATIC
BOOLEAN
SdioMemReset (
  VOID
  )
{
  if (!PollBits (PMU_CHAIN_STATUS, SDIO_MEM, SDIO_MEM)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: PD_SDIO chain status not on (0x%08x)\n", MmioRead32 (PMU_CHAIN_STATUS)));
    return FALSE;
  }

  MicroSecondDelay (20);

  MaskedWrite (PMU_MEM_PWR, SDIO_PWR, SDIO_PWR);
  if (!PollBits (PMU_MEM_STATUS, SDIO_MEM, SDIO_MEM)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: PD_SDIO memory did not go off (0x%08x)\n", MmioRead32 (PMU_MEM_STATUS)));
    MaskedWrite (PMU_MEM_PWR, SDIO_PWR, 0);
    return FALSE;
  }

  MaskedWrite (PMU_MEM_PWR, SDIO_PWR, 0);
  if (!PollBits (PMU_MEM_STATUS, SDIO_MEM, 0)) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: PD_SDIO memory did not come on (0x%08x)\n", MmioRead32 (PMU_MEM_STATUS)));
    return FALSE;
  }

  return TRUE;
}

STATIC
BOOLEAN
SdioDomainOn (
  VOID
  )
{
  BOOLEAN  MemWasOn;

  if (mOnBefore) {
    return mIdleBefore ? SdioIdle (FALSE) : TRUE;
  }

  MemWasOn = (MmioRead32 (PMU_MEM_STATUS) & SDIO_MEM) == 0;

  MaskedWrite (PMU_PWR, SDIO_PWR, 0);

  if (MemWasOn && !SdioMemReset ()) {
    return FALSE;
  }

  if (!PollBits (PMU_REPAIR_STATUS, SDIO_REPAIR, SDIO_REPAIR)) {
    DEBUG ((
      DEBUG_ERROR,
      "RK3588Dxe: SDIO Wi-Fi: PD_SDIO did not come up (REPAIR=0x%08x MEM=0x%08x)\n",
      MmioRead32 (PMU_REPAIR_STATUS),
      MmioRead32 (PMU_MEM_STATUS)
      ));
    return FALSE;
  }

  return SdioIdle (FALSE);
}

STATIC
VOID
SdioDomainRestore (
  VOID
  )
{
  if (mOnBefore) {
    if (mIdleBefore && ((MmioRead32 (PMU_IDLE) & SDIO_IDLE) == 0)) {
      SdioIdle (TRUE);
    }

    return;
  }

  if ((MmioRead32 (PMU_REPAIR_STATUS) & SDIO_REPAIR) != 0) {
    if (!SdioIdle (TRUE)) {
      MaskedWrite (PMU_REQ, SDIO_REQ, 0);
      return;                                /* never cut with its bus busy */
    }

    MaskedWrite (PMU_PWR, SDIO_PWR, SDIO_PWR);
    if (!PollBits (PMU_REPAIR_STATUS, SDIO_REPAIR, 0)) {
      DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: PD_SDIO did not switch off\n"));
    }
  } else if (!mAskedBefore) {
    /* A power-on that timed out: take the request back. */
    MaskedWrite (PMU_PWR, SDIO_PWR, SDIO_PWR);
  }
}

/* ------------------------------------------------------------ the module */

VOID
EFIAPI
SdioWifiPowerOn (
  VOID
  )
{
  UINTN  Index;

  if (!FixedPcdGetBool (PcdAcpiSdioWifiSupported) || (PcdGet8 (PcdAcpiSdioWifi) == 0) ||
      ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_ACPI) == 0))
  {
    return;
  }

  /* The state before, reads only: the CRU, the PMU, the IOC and GPIO0 are
   * always on. */
  for (Index = 0; Index < ARRAY_SIZE (mRegisters); Index++) {
    mRegistersBefore[Index] = MmioRead32 (mRegisters[Index].Address);
  }

  mOnBefore    = (MmioRead32 (PMU_REPAIR_STATUS) & SDIO_REPAIR) != 0;
  mIdleBefore  = (MmioRead32 (PMU_IDLE) & SDIO_IDLE) != 0;
  mAskedBefore = (MmioRead32 (PMU_PWR) & SDIO_PWR) == 0;
  mChanged     = TRUE;

  /* mmc-pwrseq-simple: the module off, then its 32 kHz clock on. */
  MaskedWrite (GPIO0_DR_H, REG_ON, 0);
  MaskedWrite (GPIO0_DDR_H, REG_ON, REG_ON);
  MaskedWrite (PULL_GPIO0D, 0x3, 1);
  MaskedWrite (IOMUX_GPIO0D_L_PMU2, 0xF, 0);
  MaskedWrite (IOMUX_GPIO0D_L_BUS, 0xF, 0);
  RtcClkoutOn ();

  /* The module's wake line: an input, nothing uses it yet. */
  MaskedWrite (GPIO0_DDR_L, HOST_WAKE, 0);
  MaskedWrite (PULL_GPIO0A, 0x3, 1);
  MaskedWrite (IOMUX_GPIO0A_L, 0xF, 0);

  /* sdiom1_pins */
  MaskedWrite (PULL_GPIO3A, 0x0FFF, 0x03FF);
  MaskedWrite (IOMUX_GPIO3A_L, 0xFFFF, 0x2222);
  MaskedWrite (IOMUX_GPIO3A_H, 0x00FF, 0x0022);

  MaskedWrite (CRU_CLKSEL (172), CCLK_MASK, CCLK_XIN24M);
  MaskedWrite (CRU_GATE (31), NVM_GATES, 0);
  MaskedWrite (CRU_GATE (75), SDIO_GATES, 0);
  /* released already after a reset; the write is for certainty */
  MaskedWrite (CRU_SOFTRST (75), SDIO_RESETS, 0);

  if (!SdioDomainOn ()) {
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: no power for the controller, module left off\n"));
    return;
  }

  MaskedWrite (GPIO0_DR_H, REG_ON, REG_ON);
  MicroSecondDelay (REG_ON_DELAY_US);

  DEBUG ((
    DEBUG_ERROR,
    "RK3588Dxe: SDIO Wi-Fi: on (PD_SDIO was %a); CLKSEL172=0x%08x GATE75=0x%08x STATUS=0x%08x VERID=0x%08x\n",
    mOnBefore ? "on" : "off",
    MmioRead32 (CRU_CLKSEL (172)),
    MmioRead32 (CRU_GATE (75)),
    MmioRead32 (SDIO_BASE + SDIO_STATUS),
    MmioRead32 (SDIO_BASE + SDIO_VERID)
    ));
}

VOID
EFIAPI
SdioWifiRestore (
  VOID
  )
{
  UINTN   Index;
  UINT32  Changed;

  if (!mChanged) {
    return;
  }

  mChanged = FALSE;

  /* The module off first, while its bus still has clock and pins. */
  MaskedWrite (GPIO0_DR_H, REG_ON, 0);

  SdioDomainRestore ();

  for (Index = 0; Index < ARRAY_SIZE (mRegisters); Index++) {
    Changed = (MmioRead32 (mRegisters[Index].Address) ^ mRegistersBefore[Index]) & mRegisters[Index].Mask;
    if (Changed != 0) {
      MaskedWrite (mRegisters[Index].Address, Changed, mRegistersBefore[Index] & Changed);
    }
  }

  if (mRtcBus != NULL) {
    RtcWriteClkout (mRtcBus, mClkoutBefore);
    mRtcBus = NULL;
  }

  DEBUG ((DEBUG_ERROR, "RK3588Dxe: SDIO Wi-Fi: Linux with a device tree, module and controller put back\n"));
}
