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
  PLATFORM_NAME                  = TaishanPi4M
  PLATFORM_VENDOR                = LCKFB
  PLATFORM_GUID                  = 4c6ab19e-b9a6-4ed1-9c1d-2ca437802ec3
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
  # The HYM8563 RTC shares I2C0 with the RK8602 CPU regulators. Linux with
  # the DTB drives both, and RuntimeServicesManagerDxe only turns the EFI
  # time services off when it recognises the OS as Linux at
  # ExitBootServices. If it does not, a runtime GetTime() could run on I2C0
  # in the middle of a CPU voltage change, so the firmware leaves the RTC
  # alone. The cost: an ACPI OS (Windows) gets the virtual RTC, and since
  # this board has no SPI NOR, time it sets at runtime is not kept.
  #
  DEFINE RK_RTC8563_ENABLE = FALSE

  #
  # No SPI NOR flash is fitted. The FSPI M1 pins would also collide with
  # GMAC0, so do not probe for one. Variables live on the boot device.
  #
  DEFINE RK_NOR_FLASH_ENABLE = FALSE

  #
  # "Armbian (U-Boot)": one boot of Armbian's own U-Boot from an eMMC slot,
  # through an SPL that takes requests (Silicon/Rockchip/Include/ArmbianOnce.h).
  # The option only shows when the idblock has that SPL and the slot has a FIT.
  #
  DEFINE RK_ARMBIAN_ONCE_ENABLE = TRUE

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
  # The SPL looks at the Recovery key (misc/uboot-patches), this firmware not.
  gRK3588TokenSpaceGuid.PcdRecoveryKeyMaskrom|FALSE

  # For an installer on the PC, edk2-extras docs/USB-DISK-AUTO.md
  gRockchipTokenSpaceGuid.PcdUsbDiskBoardId|0x35880001

  # SMBIOS platform config
  gRockchipTokenSpaceGuid.PcdPlatformName|"TaishanPi 4M"
  gRockchipTokenSpaceGuid.PcdPlatformVendorName|"JLCLab (LCKFB)"
  gRockchipTokenSpaceGuid.PcdFamilyName|"TaishanPi"
  gRockchipTokenSpaceGuid.PcdProductUrl|"https://wiki.lckfb.com/"
  gRockchipTokenSpaceGuid.PcdDeviceTreeName|"rk3588-lckfb-tspi-4m"

  # I2C
  #  i2c0 0x42, 0x43: RK8602/RK8603 vdd_cpu_big0/1_s0
  #  i2c1 0x42: RK8602 vdd_npu_s0 (NPU option, RK3588Dxe Npu.c)
  #  i2c4 0x11: ES8388 codec
  #  i2c6 0x5d, i2c5 0x5d: GT911 touch of a screen on DSI0, DSI1; the
  #    firmware asks it whether the screen is there (Tspi4mDsiPanel.c)
  gRockchipTokenSpaceGuid.PcdI2cSlaveAddresses|{ 0x42, 0x43, 0x42, 0x11, 0x5d, 0x5d }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBuses|{ 0x0, 0x0, 0x1, 0x4, 0x6, 0x5 }
  gRockchipTokenSpaceGuid.PcdI2cSlaveBusesRuntimeSupport|{ FALSE, FALSE, FALSE, FALSE, FALSE, FALSE }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorAddresses|{ 0x42, 0x43, 0x42 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorBuses|{ 0x0, 0x0, 0x1 }
  gRockchipTokenSpaceGuid.PcdRk860xRegulatorTags|{ $(SCMI_CLK_CPUB01), $(SCMI_CLK_CPUB23), $(SCMI_CLK_NPU) }

  #
  # PCIe/SATA/USB Combo PIPE PHY support flags and default values
  #  ComboPhy0: mini PCIe slot (pcie2x1l2), or mSATA (sata0) on the same lane
  #  ComboPhy1: M.2 E-key (pcie2x1l0)
  #  ComboPhy2: USB 3.0 host 2
  #
  gRK3588TokenSpaceGuid.PcdComboPhy0Switchable|TRUE
  gRK3588TokenSpaceGuid.PcdComboPhy1Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy2Switchable|FALSE
  gRK3588TokenSpaceGuid.PcdComboPhy0ModeDefault|$(COMBO_PHY_MODE_PCIE)
  gRK3588TokenSpaceGuid.PcdComboPhy1ModeDefault|$(COMBO_PHY_MODE_PCIE)
  gRK3588TokenSpaceGuid.PcdComboPhy2ModeDefault|$(COMBO_PHY_MODE_USB3)

  #
  # USB/DP Combo PHY support flags and default values
  #  UsbDpPhy0: USB-C (USB 3.0 + DP alt mode on lanes 2-3)
  #  UsbDpPhy1: USB 3.0 Type-A
  #
  gRK3588TokenSpaceGuid.PcdUsbDpPhy0Supported|TRUE
  gRK3588TokenSpaceGuid.PcdUsbDpPhy1Supported|TRUE
  gRK3588TokenSpaceGuid.PcdDp0LaneMux|{ 0x2, 0x3 }
  gRK3588TokenSpaceGuid.PcdDp1LaneMux|{ 0x0 }

  #
  # The USB-C port is run by the firmware (Library/UsbcPortLib: FUSB302 on
  # I2C1, VBUS GPIO2_C3, SBU bias GPIO4_A0/A1): lanes by plug orientation
  # and DisplayPort Alt Mode for DP0, "USB-C DisplayPort" in setup, on by
  # default. Off, PcdDp0LaneMux above applies as before.
  #
  gRK3588TokenSpaceGuid.PcdUsbcDpSupported|TRUE
  gRK3588TokenSpaceGuid.PcdUsbcDpDefault|1

  #
  # GMAC: RTL8211F on both, MAC-side TX delay, PHY-side RX delay
  #
  gRK3588TokenSpaceGuid.PcdGmac0Supported|TRUE
  gRK3588TokenSpaceGuid.PcdGmac1Supported|TRUE
  gRK3588TokenSpaceGuid.PcdGmac0TxDelay|0x3d
  gRK3588TokenSpaceGuid.PcdGmac1TxDelay|0x3a

  #
  # I2S
  #
  gRK3588TokenSpaceGuid.PcdI2S0Supported|TRUE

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
  # GPU for Windows (wddm-mali): "GPU for Windows (experimental)", on by
  # default here
  #
  gRK3588TokenSpaceGuid.PcdAcpiGpuDefault|1

  #
  # HDMI IN for Windows (woa-rockchip rk3xhdmirx): pins, clocks, resets and
  # the DSDT node HDRX
  #
  gRK3588TokenSpaceGuid.PcdHdmiRxSupported|TRUE

  #
  # NPU for Windows (woa-rockchip-npu): "NPU (experimental)", on by default
  # as on the RK3576 boards. vdd_npu_s0 is the RK8602 on i2c1 above.
  #
  gRK3588TokenSpaceGuid.PcdAcpiNpuSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiNpuDefault|1
  # "NPU Clock", 1 GHz by default: the RK8602 goes to 850 mV
  gRK3588TokenSpaceGuid.PcdAcpiNpuClockSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiNpuClockDefault|1

  #
  # Video decoder for Windows (woa-rockchip vdpu383, VDPU381 variant):
  # "Video decoder (experimental)", off by default until it is board-tested.
  #
  gRK3588TokenSpaceGuid.PcdAcpiVdecSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiVdecDefault|0

  #
  # eMMC HS200 for Windows (woa-rockchip dwcsdhc): "eMMC HS200 in Windows
  # (experimental)", off by default until it is board-tested. Mainline's
  # rk3588-lckfb-tspi-4m.dts marks this eMMC mmc-hs400-1_8v, so its I/O runs
  # at 1.8 V, which HS200 needs too.
  #
  gRK3588TokenSpaceGuid.PcdAcpiEmmcHs200Supported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiEmmcHs200Default|0
  # The FACS for Windows hibernation: "Hibernation (experimental)", off by
  # default.
  #
  gRK3588TokenSpaceGuid.PcdAcpiHibernateSupported|TRUE
  # The SoC's watchdog for Windows' in-box driver (AcpiTables/Wdat.aslc):
  # "Hardware watchdog (experimental)", off by default.
  #
  gRK3588TokenSpaceGuid.PcdHwWatchdogSupported|TRUE
  # Video encoder for Windows (woa-rockchip rkvenc, a test driver): "Video
  # encoder (experimental)", off by default.
  #
  gRK3588TokenSpaceGuid.PcdAcpiVencSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiVencDefault|0

  #
  # CPU frequency scaling for Windows (ACPI CPPC, AcpiTables/Cppc.asl): "CPU
  # Frequency Scaling", off by default until it is board-tested together
  # with the rest. The OS picks each cluster's clock, BL31 sets
  # vdd_cpu_big0_s0/big1_s0 (the RK8602/RK8603 tagged above, I2C0) and
  # vdd_cpu_lit_s0 (RK806 BUCK2, SPI2) to mainline's OPP voltages.
  #
  gRK3588TokenSpaceGuid.PcdAcpiCpuDvfsSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiCpuDvfsDefault|0

  #
  # Temperature sensor devices for woa-rockchip's rktsadc driver: "Thermal
  # Sensor Driver". Off by default: without the driver, on, the thermal
  # zones do not start and Windows loses its 105 C shutdown.
  #
  gRK3588TokenSpaceGuid.PcdAcpiThermalSensorSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiThermalSensorDefault|0

  #
  # Passive cooling of the GPU by Windows (AcpiTables/GpuCool.asl): "GPU
  # Thermal Throttling", for wddm-mali with GpuDvfs 1 or 2. Off by default
  # until it is board-tested.
  #
  gRK3588TokenSpaceGuid.PcdAcpiGpuCoolingSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiGpuCoolingDefault|0

  #
  # Audio amplifier enables (RockchipPlatformLib.c): BIT0 speaker
  # (GPIO4_PB2, also CAN1 RX), BIT1 headphone (GPIO1_PD5). Off until a
  # board test with the jumper in each position says what is safe; try
  # one with  build ... --pcd gRK3588TokenSpaceGuid.PcdAudioAmpEnableMask=0x3
  #
  gRK3588TokenSpaceGuid.PcdAudioAmpEnableMask|0

  #
  # TSADC hardware thermal shutdown at 110 C, CRU reset (rk3588-base.dtsi
  # gives Linux 120 C, CRU mode, low polarity; Linux reprograms it at
  # probe). Under Windows nothing else starts the TSADC. 0 disables it.
  #
  gRK3588TokenSpaceGuid.PcdTsadcTshutTemp|110000

  #
  # On-Board fan output
  #
  gRK3588TokenSpaceGuid.PcdHasOnBoardFanOutput|TRUE

  #
  # "Fan Mode" in place of "On-board Fan" and "Fan Speed": Always on (the
  # default, full speed) or Off, or Performance, Balanced and Quiet, where
  # Windows switches the fan from the package thermal zone through
  # AcpiTables/Fan.asl.
  #
  gRK3588TokenSpaceGuid.PcdAcpiFanControlSupported|TRUE
  gRK3588TokenSpaceGuid.PcdAcpiFanControlDefault|0

  #
  # Display support flags and default values
  #
  # The 10.1 inch LCKFB MIPI DSI screen on either DSI connector
  # (Library/RockchipPlatformLib/Tspi4mDsiPanel.c) comes first: a screen
  # whose touch controller answers is the display, and HDMI/DP is used
  # when there is none. The firmware drives one connector at a time on
  # one video port (VP2, or with "Four Displays (experimental)" the
  # port of that output), so with a screen attached HDMI stays dark;
  # putting HDMI first in setup's order makes a connected monitor win.
  # ("Duplicate Output" would send the panel's 800x1280 timing to HDMI.)
  #
  gRK3588TokenSpaceGuid.PcdDisplayConnectors|{CODE({
    VOP_OUTPUT_IF_MIPI0,
    VOP_OUTPUT_IF_MIPI1,
    VOP_OUTPUT_IF_HDMI0,
    VOP_OUTPUT_IF_HDMI1,
    VOP_OUTPUT_IF_DP0
  })}

  #
  # "Four Displays (experimental)" in setup, off by default: a video port
  # per output, for the Windows driver's setting Displays4 (DisplayPortMap.h).
  #
  gRK3588TokenSpaceGuid.PcdDisplayFourPortsSupported|TRUE

  #
  # DSI bring-up aid: print the DSI host, DCPHY, GRF and CRU registers
  # after the link is enabled (DwMipiDsi2Lib). Off: the screen works on
  # DSI1 since f3639a4. Turn on to compare with a Linux register dump.
  #
  gRockchipTokenSpaceGuid.PcdDsiRegisterDump|FALSE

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
  $(VENDOR_DIRECTORY)/Drivers/LogoDxe/LogoDxe.inf

  # Touch on the DSI screen: keys, an absolute pointer, and Touch Test
  $(VENDOR_DIRECTORY)/Drivers/TouchKeysDxe/TouchKeysDxe.inf
  $(VENDOR_DIRECTORY)/Drivers/TouchKeysDxe/TouchTest.inf
