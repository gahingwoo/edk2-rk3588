## @file
#
#  Copyright (c) 2014-2018, Linaro Limited. All rights reserved.
#  Copyright (c) 2023-2024, Mario Bălănică <mariobalanica02@gmail.com>
#  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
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
  PLATFORM_NAME                  = Sige7
  PLATFORM_VENDOR                = ArmSoM
  PLATFORM_GUID                  = 55447d2f-ef96-4e8e-95e9-e02834e2a1fc
  PLATFORM_VERSION               = 0.1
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
  # Where the wiring comes from: rk3588-armsom-sige7.dts of mainline Linux,
  # and, for what it leaves out (NPU supply, USB-C port, Wi-Fi power), the
  # file of the same name in ArmSoM/rockchip-kernel, linux-6.1-stan-rkr6.1.
  # Board V1.1.
  #

  # GMAC is not exposed, both Ethernet ports are RTL8125 on PCIe
  DEFINE RK3588_GMAC_ENABLE = FALSE

  #
  # HYM8563 RTC support
  # I2C location configured by PCDs below. Nothing else is on I2C6.
  #
  DEFINE RK_RTC8563_ENABLE = TRUE

  #
  # Neither device tree has a SPI NOR flash, and the FSPI M1 pins would take
  # GPIO2_B4, the SDA of the USB-C controller. Variables live on the boot
  # device.
  #
  DEFINE RK_NOR_FLASH_ENABLE = FALSE

  #
  # RK3588-based platform
  #
!include Silicon/Rockchip/RK3588/RK3588Platform.dsc.inc

################################################################################
#
# Library Class section - list of all Library Classes needed by this Platform.
#
################################################################################

[LibraryClasses.common]
  RockchipPlatformLib|$(PLATFORM_DIRECTORY)/Library/RockchipPlatformLib/RockchipPlatformLib.inf
  UsbcPortLib|$(PLATFORM_DIRECTORY)/Library/UsbcPortLib/UsbcPortLib.inf

################################################################################
#
# Pcd Section - list of all EDK II PCD Entries defined by this Platform.
#
################################################################################

[PcdsFixedAtBuild.common]
  # The board has no Recovery key, only MASKROM, RESET and PWRON
  gRK3588TokenSpaceGuid.PcdRecoveryKeyMaskrom|FALSE

  # SMBIOS platform config
  gRockchipTokenSpaceGuid.PcdPlatformName|"Sige7"
  gRockchipTokenSpaceGuid.PcdPlatformVendorName|"ArmSoM"
  gRockchipTokenSpaceGuid.PcdFamilyName|"Sige"
  gRockchipTokenSpaceGuid.PcdProductUrl|"https://docs.armsom.org/armsom-sige7"
  gRockchipTokenSpaceGuid.PcdDeviceTreeName|"rk3588-armsom-sige7"

  # I2C
  #  i2c0 0x42, 0x43: RK8602/RK8603 vdd_cpu_big0/1_s0
  #  i2c1 0x42: RK8602 vdd_npu_s0 (ArmSoM's kernel), at most 950 mV
  #  i2c6 0x51: HYM8563 RTC
  gRockchipTokenSpaceGuid.PcdI2cSlaveAddresses|{ 0x42, 0x43, 0x42, 0x51 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBuses|{ 0x0, 0x0, 0x1, 0x6 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBusesRuntimeSupport|{ FALSE, FALSE, FALSE, TRUE }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorAddresses|{ 0x42, 0x43, 0x42 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorBuses|{ 0x0, 0x0, 0x1 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorTags|{ $(SCMI_CLK_CPUB01), $(SCMI_CLK_CPUB23), $(SCMI_CLK_NPU) }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorMinVoltages|{ UINT32(550000), UINT32(550000), UINT32(550000) }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorMaxVoltages|{ UINT32(1050000), UINT32(1050000), UINT32(950000) }
  gPcf8563RealTimeClockLibTokenSpaceGuid.PcdI2cSlaveAddress|0x51
  gRockchipTokenSpaceGuid.PcdRtc8563Bus|0x6

  #
  # CPU: the boot clock, and with it the supplies as they are at power-on,
  # until the first board has shown its voltages (Rk806Configure logs them).
  # Another preset in setup sets clock and voltage together.
  #
  gRK3588TokenSpaceGuid.PcdCPULClusterClockPresetDefault|$(CPU_PERF_CLUSTER_CLOCK_PRESET_BOOTDEFAULT)
  gRK3588TokenSpaceGuid.PcdCPUB01ClusterClockPresetDefault|$(CPU_PERF_CLUSTER_CLOCK_PRESET_BOOTDEFAULT)
  gRK3588TokenSpaceGuid.PcdCPUB23ClusterClockPresetDefault|$(CPU_PERF_CLUSTER_CLOCK_PRESET_BOOTDEFAULT)
  gRK3588TokenSpaceGuid.PcdCpuVoltageKeepAtBootClock|TRUE

  # What the PMIC and the SoC recorded about the last reset, in setup
  gRK3588TokenSpaceGuid.PcdShowLastReset|TRUE

  #
  # PCIe/SATA/USB Combo PIPE PHY support flags and default values
  #  ComboPhy0: RTL8125, left port (pcie2x1l2)
  #  ComboPhy1: RTL8125, right port (pcie2x1l0)
  #  ComboPhy2: AP6275P Wi-Fi (pcie2x1l1)
  #
  gRK3588TokenSpaceGuid.PcdComboPhy0Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy1Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy2Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy0ModeDefault|$(COMBO_PHY_MODE_PCIE)
  gRK3588TokenSpaceGuid.PcdComboPhy1ModeDefault|$(COMBO_PHY_MODE_PCIE)
  gRK3588TokenSpaceGuid.PcdComboPhy2ModeDefault|$(COMBO_PHY_MODE_PCIE)

  #
  # USB/DP Combo PHY support flags and default values
  #  UsbDpPhy0: USB-C (USB 3.0 + DP alt mode)
  #  UsbDpPhy1: USB 3.0 Type-A
  #
  gRK3588TokenSpaceGuid.PcdUsbDpPhy0Supported|TRUE
  gRK3588TokenSpaceGuid.PcdUsbDpPhy1Supported|TRUE
  gRK3588TokenSpaceGuid.PcdDp0LaneMux|{ 0x2, 0x3 }
  gRK3588TokenSpaceGuid.PcdDp1LaneMux|{ 0x0 }

  #
  # The USB-C port run by the firmware (Library/UsbcPortLib): "USB-C
  # DisplayPort" in setup. Off by default: the pins are from ArmSoM's kernel
  # only and not tried on a board. Off, the port has no 5 V output.
  #
  gRK3588TokenSpaceGuid.PcdUsbcDpSupported|TRUE
  gRK3588TokenSpaceGuid.PcdUsbcDpDefault|0
  gRK3588TokenSpaceGuid.PcdUsbcI2cBus|4

  #
  # I2S0: ES8316
  #
  gRK3588TokenSpaceGuid.PcdI2S0Supported|TRUE

  #
  # HDMI0 audio for Windows (DwHdmiQpAudio.c, I2sHdmi0.asl), 16-bit to match
  # csaudiork3x's stream.
  #
  gRK3588TokenSpaceGuid.PcdHdmiAudioPreset|TRUE
  gRK3588TokenSpaceGuid.PcdHdmiAudioWordLength|16

  #
  # GPU, video decoder and encoder for Windows. Off by default: they need
  # vdd_gpu_s0 (BUCK1) and vdd_vdenc_s0 (BUCK4) at 750 mV or more, and this
  # board's library leaves both at their power-on voltage. Turn them on in
  # setup when the serial log shows that ("Sige7: BUCK1 ... left at").
  #
  gRK3588TokenSpaceGuid.PcdAcpiGpuSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiGpuDefault|0
  gRK3588TokenSpaceGuid.PcdAcpiVdecSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiVdecDefault|0
  gRK3588TokenSpaceGuid.PcdAcpiVencSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiVencDefault|0

  #
  # NPU for Windows. Off by default: turned on, the firmware sets vdd_npu_s0
  # to 800 mV, or 850 mV with "NPU Clock" at 1 GHz.
  #
  gRK3588TokenSpaceGuid.PcdAcpiNpuSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiNpuDefault|0
  gRK3588TokenSpaceGuid.PcdAcpiNpuClockSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiNpuClockDefault|0

  #
  # CPU frequency scaling for Windows (AcpiTables/Cppc.asl). BL31 sets the
  # RK8602/RK8603 on I2C0 and RK806 BUCK2, which are where the TaishanPi 4M
  # has them.
  #
  gRK3588TokenSpaceGuid.PcdAcpiCpuDvfsSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiCpuDvfsDefault|0

  #
  # More options for Windows, all off by default: eMMC HS200 (Linux has
  # mmc-hs200-1_8v), hibernation, the SoC's watchdog, the thermal sensor
  # driver and GPU passive cooling.
  #
  gRK3588TokenSpaceGuid.PcdAcpiEmmcHs200Supported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiEmmcHs200Default|0
  gRK3588TokenSpaceGuid.PcdAcpiHibernateSupported|TRUE
  gRK3588TokenSpaceGuid.PcdHwWatchdogSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiThermalSensorSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiThermalSensorDefault|0
  gRK3588TokenSpaceGuid.PcdAcpiGpuCoolingSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiGpuCoolingDefault|0

  #
  # TSADC hardware thermal shutdown at 110 C, CRU reset. Under Windows
  # nothing else starts the TSADC.
  #
  gRK3588TokenSpaceGuid.PcdTsadcTshutTemp|110000

  #
  # Fan connector (PWM1), "Fan Mode" in setup: Always on (the default), Off,
  # or Performance, Balanced and Quiet, where Windows switches the fan
  # through AcpiTables/Fan.asl.
  #
  gRK3588TokenSpaceGuid.PcdHasOnBoardFanOutput|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiFanControlSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiFanControlDefault|0

  #
  # Display support flags and default values
  #
  gRK3588TokenSpaceGuid.PcdDisplayConnectors|{CODE({
    VOP_OUTPUT_IF_HDMI0,
    VOP_OUTPUT_IF_DP0
  })}

################################################################################
#
# Components Section - list of all EDK II Modules needed by this Platform.
#
################################################################################
[Components.common]
  # ACPI Support
  $(PLATFORM_DIRECTORY)/AcpiTables/AcpiTables.inf

  # Device Tree Support
  $(PLATFORM_DIRECTORY)/DeviceTree/Mainline.inf

  # Splash screen logo
  MdeModulePkg/Logo/LogoDxe.inf
