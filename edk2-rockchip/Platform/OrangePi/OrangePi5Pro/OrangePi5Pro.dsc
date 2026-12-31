## @file
#
#  Copyright (c) 2014-2018, Linaro Limited. All rights reserved.
#  Copyright (c) 2023, Willzen Zou <github.com/WillzenZou>
#  Copyright (c) 2023, Mario Bălanică <mariobalanica02@gmail.com>
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = OrangePi5Pro
  PLATFORM_VENDOR                = OrangePi
  PLATFORM_GUID                  = 0f734438-7bb7-11ef-b25a-00163e21ee38
  PLATFORM_VERSION               = 0.2
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  VENDOR_DIRECTORY               = Platform/$(PLATFORM_VENDOR)
  PLATFORM_DIRECTORY             = $(VENDOR_DIRECTORY)/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Silicon/Rockchip/RK3588/RK3588.fdf
  RK_PLATFORM_FVMAIN_MODULES     = $(PLATFORM_DIRECTORY)/$(PLATFORM_NAME).Modules.fdf.inc

  #
  # HYM8563 RTC support
  # I2C location configured by PCDs below.
  #
  DEFINE RK_RTC8563_ENABLE = TRUE

  #
  # RK3588S-based platform
  #
!include Silicon/Rockchip/RK3588/RK3588SPlatform.dsc.inc

################################################################################
#
# Library Class section - list of all Library Classes needed by this Platform.
#
################################################################################

[LibraryClasses.common]
  RockchipPlatformLib|$(PLATFORM_DIRECTORY)/Library/RockchipPlatformLib/RockchipPlatformLib.inf

################################################################################
#
# Pcd Section - list of all EDK II PCD Entries defined by this Platform.
#
################################################################################

[PcdsFixedAtBuild.common]
  # SMBIOS platform config
  gRockchipTokenSpaceGuid.PcdPlatformName|"Orange Pi 5 Pro"
  gRockchipTokenSpaceGuid.PcdPlatformVendorName|"Orange Pi"
  gRockchipTokenSpaceGuid.PcdFamilyName|"Orange Pi 5"
  gRockchipTokenSpaceGuid.PcdProductUrl|"http://www.orangepi.org/html/hardWare/computerAndMicrocontrollers/details/Orange-Pi-5-Pro.html"
  gRockchipTokenSpaceGuid.PcdDeviceTreeName|"rk3588s-orangepi-5-pro"
  gRK3588TokenSpaceGuid.PcdConfigTableModeDefault|$(CONFIG_TABLE_MODE_ACPI)
  gRK3588TokenSpaceGuid.PcdFdtCompatModeDefault|$(FDT_COMPAT_MODE_MAINLINE)

  # I2C
  gRockchipTokenSpaceGuid.PcdI2cSlaveAddresses|{ 0x42, 0x43, 0x51, 0x10, 0x42 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBuses|{ 0x0, 0x0, 0x6, 0x6, 0x2 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBusesRuntimeSupport|{ FALSE, FALSE, TRUE, FALSE, FALSE }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorAddresses|{ 0x42, 0x43, 0x42 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorBuses|{ 0x0, 0x0, 0x2 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorTags|{ $(SCMI_CLK_CPUB01), $(SCMI_CLK_CPUB23), $(SCMI_CLK_NPU) }
  gPcf8563RealTimeClockLibTokenSpaceGuid.PcdI2cSlaveAddress|0x51
  gRockchipTokenSpaceGuid.PcdRtc8563Bus|0x6

  #
  # NPU for Windows: vdd_npu_s0 is the RK8602 at 0x42 on I2C2 above
  #
  gRK3588TokenSpaceGuid.PcdAcpiNpuSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiNpuClockSupported|TRUE

  #
  # CPU Performance default values
  #
  gRK3588TokenSpaceGuid.PcdCPULClusterClockPresetDefault|$(CPU_PERF_CLUSTER_CLOCK_PRESET_BOOTDEFAULT)
  gRK3588TokenSpaceGuid.PcdCPUB01ClusterClockPresetDefault|$(CPU_PERF_CLUSTER_CLOCK_PRESET_BOOTDEFAULT)
  gRK3588TokenSpaceGuid.PcdCPUB23ClusterClockPresetDefault|$(CPU_PERF_CLUSTER_CLOCK_PRESET_BOOTDEFAULT)

  #
  # PCIe/SATA/USB Combo PIPE PHY support flags and default values
  # Combo PHY 0 = PCIe 2.0 x1 for Ethernet NIC (pcie2x1l2 @ fe190000)
  # Combo PHY 2 is shared by USB3 (fcd00000) and M.2 NVMe PCIe (fe180000).
  # Default to USB3; M.2 NVMe is available by switching the mode at runtime.
  #
  gRK3588TokenSpaceGuid.PcdComboPhy0Switchable|TRUE
  gRK3588TokenSpaceGuid.PcdComboPhy2Switchable|TRUE
  gRK3588TokenSpaceGuid.PcdComboPhy0ModeDefault|$(COMBO_PHY_MODE_PCIE)
  gRK3588TokenSpaceGuid.PcdComboPhy2ModeDefault|$(COMBO_PHY_MODE_USB3)

  #
  # USB/DP Combo PHY support flags and default values
  #
  gRK3588TokenSpaceGuid.PcdUsbDpPhy0Supported|TRUE
  gRK3588TokenSpaceGuid.PcdDp0LaneMux|{ 0x2, 0x3 }

  #
  # I2S1 stays off: its pins are the M.2 slot's PERST#, CLKREQ# and WAKE#
  # here (GPIO4_A2, A0, A1). The ES8388 codec is on I2S2 and I2C3, which
  # ACPI does not describe yet.
  #

  #
  # HDMI audio on HDMI0 and HDMI1 (DwHdmiQpAudio.c, I2sHdmi0.asl,
  # I2sHdmi1.asl): the firmware sets up the I2S clock (i2s5_8ch for HDMI0,
  # i2s6_8ch for HDMI1) and the port's audio path at ExitBootServices for
  # each port GOP drove to a sink with audio, and publishes \_SB.I2S5 /
  # \_SB.I2S6 for worproject's rk3xi2sbus/csaudiork3x.  16-bit channel status to match
  # csaudiork3x's 16-bit stream.
  #
  gRK3588TokenSpaceGuid.PcdHdmiAudioPreset|TRUE
  gRK3588TokenSpaceGuid.PcdHdmiAudioWordLength|16


  #
  # GPU for Windows (wddm-mali): "Windows graphics driver", on by
  # default here
  #
  gRK3588TokenSpaceGuid.PcdAcpiGpuDefault|1

  #
  # The AP6256 Wi-Fi module on SDIO for Windows: "SDIO Wi-Fi
  # (experimental)", off by default, it has not run on a board
  #
  gRK3588TokenSpaceGuid.PcdAcpiSdioWifiSupported|TRUE

  #
  # Linux with the device tree resets this board early in its start. Hand
  # over the PMIC pin the way the device tree wants it, and show in setup
  # what the PMIC and the SoC recorded about the last reset.
  #
  gRK3588TokenSpaceGuid.PcdFdtReleasePmicPowerDown|TRUE
  gRK3588TokenSpaceGuid.PcdShowLastReset|TRUE

  #
  # On-Board fan output
  #
  gRK3588TokenSpaceGuid.PcdHasOnBoardFanOutput|TRUE


  #
  # Display support flags and default values
  #
  gRK3588TokenSpaceGuid.PcdDisplayForceOutputDefault|TRUE
  gRK3588TokenSpaceGuid.PcdDisplayConnectors|{CODE({
    VOP_OUTPUT_IF_HDMI0,
    VOP_OUTPUT_IF_DP0
  })}

[PcdsDynamicHii.common.DEFAULT]
  gRK3588TokenSpaceGuid.PcdCoolingFanSpeed|L"CoolingFanSpeed"|gRK3588DxeFormSetGuid|0x0|100

################################################################################
#
# Components Section - list of all EDK II Modules needed by this Platform.
#
################################################################################
[Components.common]
  # ACPI Support
  $(PLATFORM_DIRECTORY)/AcpiTables/AcpiTables.inf

  # Device Tree Support
  $(PLATFORM_DIRECTORY)/DeviceTree/Vendor.inf
  $(PLATFORM_DIRECTORY)/DeviceTree/Mainline.inf

  # Splash screen logo
  $(VENDOR_DIRECTORY)/Drivers/LogoDxe/LogoDxe.inf
