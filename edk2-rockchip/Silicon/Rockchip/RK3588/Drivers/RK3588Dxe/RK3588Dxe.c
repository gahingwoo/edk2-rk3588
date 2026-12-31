/** @file
*
*  Copyright (c) 2021, Rockchip Limited. All rights reserved.
*  Copyright (c) 2023-2024, Mario Bălănică <mariobalanica02@gmail.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
*
**/

#include <Uefi.h>
#include <Library/ArmLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/HiiLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/NonDiscoverableDeviceRegistrationLib.h>
#include <Library/CruLib.h>
#include <Library/GpioLib.h>
#include <Library/RK806.h>
#include <Library/Rk3588Pcie.h>
#include <Guid/BootSettingsFormSet.h>
#include <Guid/Fdt.h>
#include <Protocol/ExitBootServicesOsNotify.h>
#include <VarStoreData.h>
#include <Soc.h>
#include <RK3588RegsPeri.h>

#include "RK3588Dxe.h"
#include "RK3588DxeFormSetGuid.h"
#include "CpuPerformance.h"
#include "ComboPhy.h"
#include "PciExpress30.h"
#include "ConfigTable.h"
#include "FanControl.h"
#include "Tsadc.h"
#include "UsbDpPhy.h"
#include "DebugSerialPort.h"
#include "Display.h"
#include "Gpu.h"
#include "HdmiRx.h"
#include "Npu.h"
#include "OsHandover.h"
#include "SdioWifi.h"
#include "Vdec.h"
#include "Venc.h"
#include "UsbDebugMonitor.h"

extern UINT8  RK3588DxeHiiBin[];
extern UINT8  RK3588DxeStrings[];

typedef struct {
  VENDOR_DEVICE_PATH          VendorDevicePath;
  EFI_DEVICE_PATH_PROTOCOL    End;
} HII_VENDOR_DEVICE_PATH;

STATIC HII_VENDOR_DEVICE_PATH  mVendorDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
        (UINT8)(sizeof (VENDOR_DEVICE_PATH)),
        (UINT8)((sizeof (VENDOR_DEVICE_PATH)) >> 8)
      }
    },
    RK3588DXE_FORMSET_GUID
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      (UINT8)(END_DEVICE_PATH_LENGTH),
      (UINT8)((END_DEVICE_PATH_LENGTH) >> 8)
    }
  }
};

#define SATA_CAP         0x0000
#define  SATA_CAP_SSS    BIT27
#define SATA_PI          0x000C
#define SATA_CMD         0x0118
#define  SATA_CMD_FBSCP  BIT22

static UINTN  AhciReg[3] = {
  0xFE210000,
  0xFE220000,
  0xFE230000,
};

STATIC
VOID
InstallSataDevices (
  VOID
  )
{
  UINT32  Index;
  UINT32  PcieSlotIndex;
  UINT32  ComPhyMode[] = {
    PcdGet32 (PcdComboPhy0Mode),
    PcdGet32 (PcdComboPhy1Mode),
    PcdGet32 (PcdComboPhy2Mode)
  };

  for (Index = 0; Index < ARRAY_SIZE (ComPhyMode); Index++) {
    if (ComPhyMode[Index] == COMBO_PHY_MODE_SATA) {
      /* Enable power at the M.2 PCIe/SATA slots */
      switch (Index) {
        case 0:
          PcieSlotIndex = PCIE_SEGMENT_PCIE20L2;
          break;
        case 1:
          PcieSlotIndex = PCIE_SEGMENT_PCIE20L0;
          break;
        case 2:
          PcieSlotIndex = PCIE_SEGMENT_PCIE20L1;
          break;
        default:
          ASSERT (FALSE);
          continue;
      }

      PcieIoInit (PcieSlotIndex);
      PciePowerEn (PcieSlotIndex, TRUE);

      /* Set port implemented flag */
      MmioWrite32 (AhciReg[Index] + SATA_PI, 0x1);

      /* Supports staggered spin-up */
      /* Disable for now, otherwise NetBSD seems to not pick up any drive? */
      MmioAndThenOr32 (AhciReg[Index] + SATA_CAP, ~SATA_CAP_SSS, 0);

      /* Supports FIS-based switching */
      MmioOr32 (AhciReg[Index] + SATA_CMD, SATA_CMD_FBSCP);

      RegisterNonDiscoverableMmioDevice (
        NonDiscoverableDeviceTypeAhci,
        NonDiscoverableDeviceDmaTypeNonCoherent,
        NULL,
        NULL,
        1,
        AhciReg[Index],
        SIZE_4KB
        );
    }
  }
}

/**
  Set the string TargetId, in every language the package has, to Prefix
  followed by the string SourceId of that language.  (As RK3576Dxe does.)
**/
STATIC
VOID
RK3588SetStringPerLanguage (
  IN EFI_HII_HANDLE  HiiHandle,
  IN EFI_STRING_ID   TargetId,
  IN CONST CHAR16    *Prefix,
  IN EFI_STRING_ID   SourceId
  )
{
  CHAR8   *Languages;
  CHAR8   *Lang;
  CHAR8   *Next;
  CHAR16  *Source;
  CHAR16  Text[128];

  Languages = HiiGetSupportedLanguages (HiiHandle);
  if (Languages == NULL) {
    return;
  }

  for (Lang = Languages; *Lang != '\0'; Lang = Next) {
    for (Next = Lang; (*Next != '\0') && (*Next != ';'); Next++) {
    }

    if (*Next == ';') {
      *Next++ = '\0';
    }

    Source = HiiGetString (HiiHandle, SourceId, Lang);
    if (Source == NULL) {
      continue;
    }

    UnicodeSPrint (Text, sizeof (Text), L"%s %s", Prefix, Source);
    HiiSetString (HiiHandle, TargetId, Text, Lang);
    FreePool (Source);
  }

  FreePool (Languages);
}

//
// CRU GLBRST_ST, the SoC's record of its last global resets.
//
#define CRU_GLBRST_ST  (0xFD7C0000 + 0x0C04)

STATIC CHAR16  mLastReset[64];

/**
  Note what the PMIC and the SoC say about the last reset, before anything
  else changes it. Rk806Configure () must have run.
**/
STATIC
VOID
RecordLastReset (
  VOID
  )
{
  UINT32  SocStatus;
  UINT8   OnSource;
  UINT8   OffSource;

  SocStatus = MmioRead32 (CRU_GLBRST_ST);

  if (RETURN_ERROR (RK806GetPowerSources (MASTER, &OnSource, &OffSource))) {
    UnicodeSPrint (mLastReset, sizeof (mLastReset), L"PMIC ?  SoC 0x%08x", SocStatus);
  } else {
    UnicodeSPrint (
      mLastReset,
      sizeof (mLastReset),
      L"on 0x%02x  off 0x%02x  SoC 0x%08x",
      OnSource,
      OffSource,
      SocStatus
      );
  }

  DEBUG ((DEBUG_INFO, "RK3588Dxe: last reset: %s\n", mLastReset));
}

/**
  The board library puts the RK806's PWRCTRL1 pin on its power-down function,
  so that TF-A can switch the board off through GPIO0_A2 (PMIC_SLEEP1).

  Linux's device trees want that function off (rk806_dvs1_null), but Linux
  gets there in two steps: the driver core applies the PMIC node's pmic_pins
  first, which hands GPIO0_A2 to the SoC's sleep signal, and skips the RK806's
  own pin states because the RK806 pin controller does not exist yet. Until it
  does, anything the SoC drives on that pin can switch the board off. U-Boot
  leaves the function off, so Linux never meets this elsewhere.

  Only for Linux with a device tree: its RK806 driver powers the board off
  over SPI. Everything else still needs the pin.
**/
STATIC
VOID
EFIAPI
ReleasePmicPowerDownPin (
  IN EXIT_BOOT_SERVICES_OS_CONTEXT  *Context
  )
{
  VOID  *Fdt;

  if (Context->OsType != ExitBootServicesOsLinux) {
    return;
  }

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gFdtTableGuid, &Fdt)) || (Fdt == NULL)) {
    return;
  }

  if (RETURN_ERROR (RK806PinSetFunction (MASTER, 1, 0))) { // rk806_dvs1_null
    DEBUG ((DEBUG_ERROR, "RK3588Dxe: cannot release the PMIC power-down pin\n"));
  }
}

STATIC
VOID
RegisterPmicPinHandover (
  VOID
  )
{
  EFI_STATUS                             Status;
  EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL  *Notify;

  Status = gBS->LocateProtocol (&gExitBootServicesOsNotifyProtocolGuid, NULL, (VOID **)&Notify);
  if (!EFI_ERROR (Status)) {
    Status = Notify->RegisterHandler (Notify, ReleasePmicPowerDownPin);
  }

  ASSERT_EFI_ERROR (Status);
}

STATIC
EFI_STATUS
EFIAPI
InstallHiiPages (
  VOID
  )
{
  EFI_STATUS      Status;
  EFI_HII_HANDLE  HiiHandle;
  EFI_HANDLE      DriverHandle;
  CHAR8           *PlatformName;
  CHAR16          Name[64];

  DriverHandle = NULL;
  Status       = gBS->InstallMultipleProtocolInterfaces (
                        &DriverHandle,
                        &gEfiDevicePathProtocolGuid,
                        &mVendorDevicePath,
                        NULL
                        );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  HiiHandle = HiiAddPackages (
                &gRK3588DxeFormSetGuid,
                DriverHandle,
                RK3588DxeStrings,
                RK3588DxeHiiBin,
                NULL
                );

  if (HiiHandle == NULL) {
    gBS->UninstallMultipleProtocolInterfaces (
           DriverHandle,
           &gEfiDevicePathProtocolGuid,
           &mVendorDevicePath,
           NULL
           );
    return EFI_OUT_OF_RESOURCES;
  }

  //
  // Name the form after the board, as RK3576Dxe does: "TaishanPi 4M
  // Platform Configuration" instead of the generic "Rockchip ...", per
  // language.  A failure leaves the static title, so it is not propagated.
  //
  PlatformName = (CHAR8 *)PcdGetPtr (PcdPlatformName);
  if ((PlatformName != NULL) && (PlatformName[0] != '\0')) {
    UnicodeSPrint (Name, sizeof (Name), L"%a", PlatformName);
    RK3588SetStringPerLanguage (
      HiiHandle,
      STRING_TOKEN (STR_FORM_SET_TITLE),
      Name,
      STRING_TOKEN (STR_PLATFORM_CONFIGURATION)
      );
  }

  if (FixedPcdGetBool (PcdShowLastReset)) {
    HiiSetString (HiiHandle, STRING_TOKEN (STR_LAST_RESET_VALUE), mLastReset, NULL);
  }

  return EFI_SUCCESS;
}

/**
  The boot settings variables (PlatformBootManagerLib's Boot Settings page):
  DefaultBootOs (DefaultBoot.c, PcdDefaultBootOs): 0 to 5 and 255 mean
  something.  OsPickerTimeout (OsPicker.c, PcdOsPickerTimeout): 0 to 30
  seconds.  BootStyle (BootSettings.c): 0 quick start, 1 normal boot.
  A missing or out of range one is set to its default, as RK3576Dxe does.
**/
STATIC
VOID
SetupDefaultBootOsVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (L"DefaultBootOs", &gRK3588DxeFormSetGuid, NULL, &Size, &Var8);
  if (EFI_ERROR (Status) || ((Var8 > 5) && (Var8 != 255))) {
    Status = PcdSet8S (PcdDefaultBootOs, FixedPcdGet8 (PcdDefaultBootOsDefault));
    ASSERT_EFI_ERROR (Status);
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (L"OsPickerTimeout", &gRK3588DxeFormSetGuid, NULL, &Size, &Var8);
  if (EFI_ERROR (Status) || (Var8 > 30)) {
    Status = PcdSet8S (PcdOsPickerTimeout, FixedPcdGet8 (PcdOsPickerTimeoutDefault));
    ASSERT_EFI_ERROR (Status);
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (BOOT_STYLE_VARIABLE, &gRK3588DxeFormSetGuid, NULL, &Size, &Var8);
  if (EFI_ERROR (Status) || (Var8 > BOOT_STYLE_NORMAL)) {
    Var8   = BOOT_STYLE_QUICK;
    Status = gRT->SetVariable (
                    BOOT_STYLE_VARIABLE,
                    &gRK3588DxeFormSetGuid,
                    EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                    sizeof (Var8),
                    &Var8
                    );
    ASSERT_EFI_ERROR (Status);
  }
}

//
// "Save OS variable changes at reset" (PcdNvStoreFlush): RkFvbDxe
// (RkFvbRt.c) reads it at ExitBootServices. On by default.
//
STATIC
VOID
SetupNvStoreFlushVariables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (L"NvStoreFlush", &gRK3588DxeFormSetGuid, NULL, &Size, &Var8);
  if (EFI_ERROR (Status) || (Var8 > 1)) {
    Status = PcdSet8S (PcdNvStoreFlush, 1);
    ASSERT_EFI_ERROR (Status);
  }
}

//
// "eMMC HS200 in Windows (experimental)" (PcdAcpiEmmcHs200): AcpiPlatformDxe
// hands it to the OS as SDC3.EHS2.
//
STATIC
VOID
SetupEmmcHs200Variables (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       Size;
  UINT8       Var8;

  if (!FixedPcdGetBool (PcdAcpiEmmcHs200Supported)) {
    return;
  }

  Size   = sizeof (Var8);
  Status = gRT->GetVariable (L"AcpiEmmcHs200", &gRK3588DxeFormSetGuid, NULL, &Size, &Var8);
  if (EFI_ERROR (Status) || (Var8 > 1)) {
    Status = PcdSet8S (PcdAcpiEmmcHs200, FixedPcdGet8 (PcdAcpiEmmcHs200Default));
    ASSERT_EFI_ERROR (Status);
  }
}

STATIC
EFI_STATUS
EFIAPI
SetupVariables (
  VOID
  )
{
  SetupCpuPerfVariables ();
  SetupCpuDvfsVariables ();
  SetupComboPhyVariables ();
  SetupPcie30Variables ();
  SetupConfigTableVariables ();
  SetupCoolingFanVariables ();
  SetupUsbDpPhyVariables ();
  SetupDebugSerialPortVariables ();
  SetupDisplayVariables ();
  SetupGpuVariables ();
  SetupNpuVariables ();
  SetupVdecVariables ();
  SetupThermalVariables ();
  SetupEmmcHs200Variables ();
  SetupVencVariables ();
  SetupSdioWifiVariables ();
  SetupDefaultBootOsVariables ();
  SetupNvStoreFlushVariables ();

  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
AfterApplyVariablesInit (
  VOID
  )
{
  InstallSataDevices ();
}

STATIC
VOID
EFIAPI
InstallConfigAppliedProtocol (
  VOID
  )
{
  EFI_HANDLE  Handle = NULL;
  EFI_STATUS  Status;

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gRockchipPlatformConfigAppliedProtocolGuid,
                  NULL,
                  NULL
                  );
  ASSERT_EFI_ERROR (Status);
}

STATIC
VOID
EFIAPI
ApplyVariables (
  VOID
  )
{
  ApplyCpuClockVariables ();
  ApplyComboPhyVariables ();
  ApplyPcie30Variables ();
  ApplyConfigTableVariables ();
  ApplyCoolingFanVariables ();
  ApplyUsbDpPhyVariables ();
  ApplyDebugSerialPortVariables ();
  ApplyDisplayVariables ();

  InstallConfigAppliedProtocol ();

  AfterApplyVariablesInit ();
}

STATIC
VOID
RK3588SetupAudio (
  IN VOID
  )
{
  // Source PLL, ACPI expects this exact rate.
  HAL_CRU_ClkSetFreq (PLL_AUPLL, 786432000);

  // Warning: Only enable I2S if present.
  // E.g. Enabling I2S1 on OPI5+ causes PCIe devices to disappear
  if (FixedPcdGetBool (PcdI2S0Supported)) {
    // Configure I2S0 (e.g. Orange Pi 5 Plus)
    GpioPinSetFunction (1, GPIO_PIN_PD4, 2); // i2s0_sdi0
    GpioPinSetFunction (1, GPIO_PIN_PC7, 1); // i2s0_sdo0

    GpioPinSetFunction (1, GPIO_PIN_PC5, 1); // i2s0_lrck
    GpioPinSetFunction (1, GPIO_PIN_PC3, 1); // i2s0_sclk
    GpioPinSetFunction (1, GPIO_PIN_PC2, 1); // i2s0_mclk

    HAL_CRU_ClkSetMux (CLK_I2S0_8CH_TX_SRC, 0x1); // clk_aupll_mux
    HAL_CRU_ClkSetMux (MCLK_I2S0_8CH_TX, 0x1);    // clk_i2s0_8ch_tx_frac
  }

  if (FixedPcdGetBool (PcdI2S1Supported)) {
    // Configure I2S1 (e.g. Orange Pi 5)
    GpioPinSetFunction (4, GPIO_PIN_PA6, 3); // i2s1m0_sdi1
    GpioPinSetFunction (4, GPIO_PIN_PB4, 3); // i2s1m0_sdo3

    GpioPinSetFunction (4, GPIO_PIN_PA2, 3); // i2s1m0_lrck
    GpioPinSetFunction (4, GPIO_PIN_PA1, 3); // i2s1m0_sclk
    GpioPinSetFunction (4, GPIO_PIN_PA0, 3); // i2s1m0_mclk

    // CLK_I2S1_8CH_TX_SRC fixed parent: PLL_CPLL
    HAL_CRU_ClkSetMux (MCLK_I2S1_8CH_TX, 0x1); // clk_i2s1_8ch_tx_frac
  }
}

EFI_STATUS
RK3588InitPeripherals (
  IN VOID
  )
{
  DEBUG ((DEBUG_INIT, "RK3588InitPeripherals: Entry\n"));

  RK3588SetupAudio ();

  Rk806Configure ();

  if (FixedPcdGetBool (PcdShowLastReset)) {
    RecordLastReset ();
  }

  return EFI_SUCCESS;
}

STATIC VOID
SetFlashAttributeToUncache (
  VOID
  )
{
  EFI_STATUS                       Status;
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  desp = { 0 };

  Status = gDS->AddMemorySpace (
                  EfiGcdMemoryTypeMemoryMappedIo,
                  PcdGet64 (FspiBaseAddr),
                  SIZE_64KB,
                  EFI_MEMORY_UC | EFI_MEMORY_RUNTIME
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RTC: Failed to add memory space Status = %r\n", Status));
    return;
  }

  Status = gDS->GetMemorySpaceDescriptor (PcdGet64 (FspiBaseAddr), &desp);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: GetMemorySpaceDescriptor failed = %x\n", __FUNCTION__, Status));
    return;
  }

  Status = gDS->SetMemorySpaceAttributes (
                  PcdGet64 (FspiBaseAddr),
                  SIZE_64KB,
                  EFI_MEMORY_UC | EFI_MEMORY_RUNTIME
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: Failed to set memory attributes Status = %x\n", __FUNCTION__, Status));
  }

  Status = gDS->AddMemorySpace (
                  EfiGcdMemoryTypeMemoryMappedIo,
                  PcdGet64 (CruBaseAddr),
                  SIZE_64KB,
                  EFI_MEMORY_UC | EFI_MEMORY_RUNTIME
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RTC: Failed to add memory space Status = %r\n", Status));
    return;
  }

  Status = gDS->GetMemorySpaceDescriptor (PcdGet64 (CruBaseAddr), &desp);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: GetMemorySpaceDescriptor failed = %x\n", __FUNCTION__, Status));
    return;
  }

  Status = gDS->SetMemorySpaceAttributes (
                  PcdGet64 (CruBaseAddr),
                  SIZE_64KB,
                  EFI_MEMORY_UC | EFI_MEMORY_RUNTIME
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "%a: Failed to set memory attributes Status = %x\n", __FUNCTION__, Status));
  }
}

STATIC
VOID
EFIAPI
OnEfiVariableWriteArchRegistrationEvent (
  IN  EFI_EVENT  Event,
  IN  VOID       *Context
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  *HandleBuffer;
  UINTN       NumProtocols;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiVariableWriteArchProtocolGuid,
                  NULL,
                  &NumProtocols,
                  &HandleBuffer
                  );
  if (EFI_ERROR (Status)) {
    if (Status != EFI_NOT_FOUND) {
      DEBUG ((DEBUG_WARN, "Couldn't locate gEfiVariableWriteArchProtocolGuid. Status=%r\n", Status));
    }

    return;
  }

  gBS->CloseEvent (Event);

  Status = SetupVariables ();
  if (Status != EFI_SUCCESS) {
    DEBUG ((DEBUG_ERROR, "Couldn't setup NV vars. Status=%r\n", Status));
  }

  ApplyVariables ();

  UsbDebugInit ();

  Status = InstallHiiPages ();
  if (Status != EFI_SUCCESS) {
    DEBUG ((DEBUG_ERROR, "Couldn't install RK3588Dxe HII pages. Status=%r\n", Status));
  }
}

VOID
EFIAPI
RK3588NotifyReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  //
  // We set CPU voltages late on first notification of the ReadyToBoot event because
  // the user should have a chance to dial settings back in case they've set values that are
  // too high and/or the power supply is insufficient. Setting them earlier may prevent this.
  // The default values provide enough performance for the UEFI environment, so there's
  // really no need to set them early.
  //

  DEBUG ((DEBUG_INFO, "%a: called. Configure CPU voltages once.\n", __FUNCTION__));

  ApplyCpuVoltageVariables ();

  //
  // What the GPU, the NPU and the video blocks were like before the calls
  // below: Linux with a device tree gets that back (OsHandover.c).
  //
  OsHandoverRecord ();

  //
  // The GPU, only if the board supports it, setup asks for it and the OS
  // gets ACPI (Gpu.c checks all three).
  //
  GpuPowerOn ();

  if (FixedPcdGetBool (PcdFdtReleasePmicPowerDown)) {
    RegisterPmicPinHandover ();
  }

  //
  // The HDMI receiver's clocks and resets, for an OS without a clock driver
  // (HdmiRx.c checks PcdHdmiRxSupported).
  //
  HdmiRxPowerOn ();

  //
  // The NPU, only if the board supports it, setup asks for it and the OS
  // gets ACPI (Npu.c checks all three). After the CPU voltages, for the same
  // reason: setup stays reachable if a board cannot take it.
  //
  NpuPowerOn ();

  //
  // The video decoder, under the same three conditions (Vdec.c).
  //
  VdecPowerOn ();

  //
  // The video encoder, likewise (Venc.c).
  //
  VencPowerOn ();

  //
  // The SDIO Wi-Fi module, likewise (SdioWifi.c).
  //
  SdioWifiPowerOn ();

  OsHandoverRegister ();

  gBS->CloseEvent (Event);
}

EFI_STATUS
EFIAPI
RK3588EntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  VOID        *EfiVariableArchRegistrationEvent;
  EFI_EVENT   Event;

  PlatformEarlyInit ();

  //
  // Thermal shutdown as early as this driver runs, in every config table
  // mode: Linux resets the TSADC at probe and programs its own.
  //
  TsadcInit ((INT32)FixedPcdGet32 (PcdTsadcTshutTemp));

  //
  // We actually depend on gEfiVariableWriteArchProtocolGuid but don't want to
  // delay the entire driver, so we create a notify event on protocol arrival instead
  // and set up the variables & HII data in the callback.
  //
  EfiCreateProtocolNotifyEvent (
    &gEfiVariableWriteArchProtocolGuid,
    TPL_CALLBACK,
    OnEfiVariableWriteArchRegistrationEvent,
    NULL,
    &EfiVariableArchRegistrationEvent
    );

  Status = EfiCreateEventReadyToBootEx (
             TPL_CALLBACK,
             RK3588NotifyReadyToBoot,
             NULL,
             &Event
             );
  ASSERT_EFI_ERROR (Status);

  Status = RK3588InitPeripherals ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  SetFlashAttributeToUncache ();

  return Status;
}
