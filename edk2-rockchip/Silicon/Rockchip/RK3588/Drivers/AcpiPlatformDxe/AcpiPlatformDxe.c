/** @file
 *
 *  ACPI platform driver
 *
 *  Copyright (c) 2020, Jeremy Linton
 *  Copyright (c) 2024, Mario Bălănică <mariobalanica02@gmail.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <IndustryStandard/AcpiAml.h>
#include <IndustryStandard/Acpi65.h>
#include <IndustryStandard/WatchdogActionTable.h>
#include <Protocol/ExitBootServicesOsNotify.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/NonDiscoverableDevice.h>
#include <Protocol/RockchipDsiPanel.h>
#include <Library/AcpiLib.h>
#include <Library/ArmSmcLib.h>
#include <Library/PcdLib.h>
#include <AcpiHelperMacros.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <AcpiTables.h>
#include <RK3588Cppc.h>
#include <VarStoreData.h>

#include "PcieNvme.h"
#include "Watchdog.h"

STATIC CONST EFI_GUID  mAcpiTableFile = {
  0x7E374E25, 0x8E01, 0x4FEE, { 0x87, 0xf2, 0x39, 0x0C, 0x23, 0xC6, 0x06, 0xCD }
};

STATIC EFI_ACPI_SDT_PROTOCOL        *mAcpiSdtProtocol;
STATIC EFI_ACPI_DESCRIPTION_HEADER  *mDsdtTable;
STATIC EFI_ACPI_DESCRIPTION_HEADER  *mGpuSsdtTable;    // NULL: not installed

STATIC BOOLEAN  mIsSdmmcBoot = FALSE;

#define SDT_PATTERN_LEN  (AML_NAME_SEG_SIZE + 1)

//
// Simple NameOp integer patcher.
// Does not allocate memory and can be safely used at ExitBootServices.
//
STATIC
EFI_STATUS
AcpiUpdateSdtNameInteger (
  IN  EFI_ACPI_DESCRIPTION_HEADER  *AcpiTable,
  IN  CHAR8                        Name[AML_NAME_SEG_SIZE],
  IN  UINTN                        Value
  )
{
  UINTN   Index;
  CHAR8   Pattern[SDT_PATTERN_LEN];
  UINT8   *SdtPtr;
  UINT32  DataSize;
  UINT32  ValueOffset;

  if (AcpiTable->Length <= SDT_PATTERN_LEN) {
    return EFI_INVALID_PARAMETER;
  }

  SdtPtr = (UINT8 *)AcpiTable;
  //
  // Do a single NameOp variable replacement. These are of the
  // form "08 XXXX SIZE VAL", where SIZE is: 0A=byte, 0B=word, 0C=dword,
  // XXXX is the name and VAL is the value.
  //
  Pattern[0] = AML_NAME_OP;
  CopyMem (Pattern + 1, Name, AML_NAME_SEG_SIZE);

  ValueOffset = SDT_PATTERN_LEN + 1;

  for (Index = 0; Index < (AcpiTable->Length - SDT_PATTERN_LEN); Index++) {
    if (CompareMem (SdtPtr + Index, Pattern, SDT_PATTERN_LEN) == 0) {
      switch (SdtPtr[Index + SDT_PATTERN_LEN]) {
        case AML_QWORD_PREFIX:
          DataSize = sizeof (UINT64);
          break;
        case AML_DWORD_PREFIX:
          DataSize = sizeof (UINT32);
          break;
        case AML_WORD_PREFIX:
          DataSize = sizeof (UINT16);
          break;
        case AML_ONE_OP:
        case AML_ZERO_OP:
          ValueOffset--;
        // Fallthrough
        case AML_BYTE_PREFIX:
          DataSize = sizeof (UINT8);
          break;
        default:
          return EFI_UNSUPPORTED;
      }

      CopyMem (SdtPtr + Index + ValueOffset, &Value, DataSize);
      return EFI_SUCCESS;
    }
  }

  return EFI_NOT_FOUND;
}

STATIC
VOID
EFIAPI
AcpiDsdtFixupStatus (
  IN EFI_ACPI_SDT_PROTOCOL  *AcpiSdtProtocol,
  IN EFI_ACPI_HANDLE        TableHandle
  )
{
  EFI_STATUS  Status;
  UINTN       Index;

  struct {
    CHAR8      *ObjectPath;
    BOOLEAN    Enabled;
  } DevStatus[] = {
    { "\\_SB.PCI0.PST0", PcdGet32 (PcdPcie30State) == PCIE30_STATE_ENABLED  },
    { "\\_SB.PCI1.PST1", PcdGet32 (PcdPcie30State) == PCIE30_STATE_ENABLED &&
      FixedPcdGetBool (PcdPcie30x2Supported) &&
      PcdGet8 (PcdPcie30PhyMode) != PCIE30_PHY_MODE_AGGREGATION },
    { "\\_SB.PCI2.PST2", PcdGet32 (PcdComboPhy1Mode) == COMBO_PHY_MODE_PCIE ||
      (PcdGet32 (PcdPcie30State) == PCIE30_STATE_ENABLED &&
      (PcdGet8 (PcdPcie30PhyMode) & 0x1) != 0) },
    { "\\_SB.PCI3.PST3", PcdGet32 (PcdComboPhy2Mode) == COMBO_PHY_MODE_PCIE ||
      (PcdGet32 (PcdPcie30State) == PCIE30_STATE_ENABLED &&
      (PcdGet8 (PcdPcie30PhyMode) & 0x2) != 0) },

    { "\\_SB.PCI4.PST4", PcdGet32 (PcdComboPhy0Mode) == COMBO_PHY_MODE_PCIE },
    { "\\_SB.ATA0._STA", PcdGet32 (PcdComboPhy0Mode) == COMBO_PHY_MODE_SATA },
    { "\\_SB.ATA1._STA", PcdGet32 (PcdComboPhy1Mode) == COMBO_PHY_MODE_SATA },
    { "\\_SB.ATA2._STA", PcdGet32 (PcdComboPhy2Mode) == COMBO_PHY_MODE_SATA },

    //
    // The USB-C port controller for the OS (a board's PDC0 under its I2C
    // bus, TaishanPi 4M: I2C1), only with "USB-C DisplayPort" on: off, the
    // firmware never manages the port and the PHY keeps its fixed lanes.
    //
    { "\\_SB.I2C1.PDC0._STA", !FixedPcdGetBool (PcdUsbcDpSupported) || PcdGet8 (PcdUsbcDp) != 0 },
  };

  for (Index = 0; Index < ARRAY_SIZE (DevStatus); Index++) {
    if (DevStatus[Index].Enabled == FALSE) {
      Status = AcpiAmlObjectUpdateInteger (
                 AcpiSdtProtocol,
                 TableHandle,
                 DevStatus[Index].ObjectPath,
                 0x0
                 );
      if (EFI_ERROR (Status)) {
        DEBUG ((
          DEBUG_ERROR,
          "AcpiPlatform: Failed to patch %a. Status=%r\n",
          DevStatus[Index].ObjectPath,
          Status
          ));
      }
    }
  }
}

//
// The board's fan SSDT (OEM table ID "RKFAN") is installed only when the
// board supports "Fan Mode" (PcdAcpiFanControlSupported) and it is set to
// Performance, Balanced or Quiet, not Always on or Off.  Without it the
// thermal zones still report the temperature but have no active trip
// points, so the OS leaves the fan as the firmware set it.  With it,
// \_SB.FTON is the mode's on-point in tenths of a kelvin; the board's
// Fan.asl derives every trip point and its hysteresis from it.  The ACPI
// table protocol recomputes the checksum when the table is installed.
//
#define FAN_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'F', 'A', 'N', ' ', ' ', ' ')

//
// The GPU SSDT (Gpu.asl, OEM table ID "RKGPU") is installed only when the
// board supports the GPU option (PcdAcpiGpuSupported) and it is enabled in
// setup (PcdAcpiGpu); RK3588Dxe powers the GPU under the same condition.
//
#define GPU_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'G', 'P', 'U', ' ', ' ', ' ')

//
// The NPU SSDT (Npu.asl, OEM table ID "RKNPU") is installed only when the
// board supports the NPU option (PcdAcpiNpuSupported) and it is enabled in
// setup (PcdAcpiNpu); RK3588Dxe powers the NPU under the same condition.
// Its _STA also reads the power domains, so a table installed with the NPU
// off would still report no device.
//
#define NPU_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'N', 'P', 'U', ' ', ' ', ' ')

//
// The video decoder SSDT (Vdec.asl, OEM table ID "RKVDEC"), the same way:
// only with PcdAcpiVdecSupported and "Video decoder (experimental)" on;
// RK3588Dxe powers the decoder under the same condition (Vdec.c).
//
#define VDEC_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'V', 'D', 'E', 'C', ' ', ' ')

//
// The GPU passive cooling SSDT (GpuCool.asl, OEM table ID "RKGPUC"): only
// with PcdAcpiGpuCoolingSupported and "GPU Thermal Throttling" on.
//
#define GPU_COOL_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'G', 'P', 'U', 'C', ' ', ' ')

//
// The video encoder SSDT (Venc.asl, OEM table ID "RKVENC"), the same way.
//
#define VENC_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'V', 'E', 'N', 'C', ' ', ' ')

//
// The SDIO Wi-Fi SSDT (SdioWifi.asl, OEM table ID "RKSDIO"), the same way.
//
#define SDIO_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'S', 'D', 'I', 'O', ' ', ' ')

//
// The CPU DVFS tables, the SSDT "RKCPPC" (Cppc.asl) and the PCCT
// (Pcct.aslc), go in together or not at all: only on a board that sets
// PcdAcpiCpuDvfsSupported, with "CPU Frequency Scaling" on in setup, and
// once BL31 has agreed to serve the PCC subspace at the address the tables
// give (RK_SIP_CPPC_ENABLE).  A BL31 without the service answers SMC_UNK and
// the OS never sees a _CPC whose doorbell nobody answers.
//
#define CPPC_SSDT_OEM_TABLE_ID  SIGNATURE_64 ('R', 'K', 'C', 'P', 'P', 'C', ' ', ' ')

#define SCMI_CLK_CPUB01  2
#define SCMI_CLK_CPUB23  3

STATIC INT8  mCpuDvfsReady = -1;    // -1 not asked yet, 0 no, 1 yes

//
// (I2C bus << 8) | address of the RK860x the board tags with ClockId, or 0.
//
STATIC
UINT32
CpuDvfsBigRegulator (
  IN UINT8  ClockId
  )
{
  UINT8  *Addresses = PcdGetPtr (PcdRk860xRegulatorAddresses);
  UINT8  *Buses     = PcdGetPtr (PcdRk860xRegulatorBuses);
  UINT8  *Tags      = PcdGetPtr (PcdRk860xRegulatorTags);
  UINTN  Count      = PcdGetSize (PcdRk860xRegulatorTags);
  UINTN  Index;

  if ((PcdGetSize (PcdRk860xRegulatorAddresses) < Count) ||
      (PcdGetSize (PcdRk860xRegulatorBuses) < Count))
  {
    return 0;
  }

  for (Index = 0; Index < Count; Index++) {
    if (Tags[Index] == ClockId) {
      return ((UINT32)Buses[Index] << 8) | Addresses[Index];
    }
  }

  return 0;
}

//
// What CpuDvfsReady found, for the OS to read without a serial console:
// the volatile variable CpuDvfsDiag (boot service + runtime access) in
// gRk3588CpuDvfsDiagGuid, an array of UINT32:
//
//   [0] version (1)         [1] stage reached (CPU_DVFS_STAGE_*)
//   [2] RK_SIP_CPPC_ENABLE x0  [3] PCC base   [4] doorbell register
//   [5] doorbell probe (bit 0 DAT write sets B2A status, bit 1 CMD write
//       does, bit 8 probe ran)
//   [6] BL31 doorbell IRQs before the firmware's test ring, [7] after
//   [8] PCC Read commands BL31 handled after it
//   [9] BL31's poll timer ticks by then (0: the poll timer does not run)
//
// Windows: GetFirmwareEnvironmentVariableEx (L"CpuDvfsDiag",
// L"{5c8a0e2d-3f6b-4e71-9a2c-7d14b6e0c3a9}", ...) as an administrator.
//
#define CPU_DVFS_STAGE_OFF          0   // unsupported or off in setup
#define CPU_DVFS_STAGE_NO_REGS      1   // no CPUB01/CPUB23 regulator tags
#define CPU_DVFS_STAGE_ENABLE_FAIL  2   // BL31 refused or does not know the call
#define CPU_DVFS_STAGE_MISMATCH     3   // BL31's PCC base/size/doorbell unexpected
#define CPU_DVFS_STAGE_NO_IRQ       4   // the test doorbell never reached BL31
#define CPU_DVFS_STAGE_INSTALLED    5   // PCCT and RKCPPC installed

STATIC EFI_GUID  mCpuDvfsDiagGuid = {
  0x5c8a0e2d, 0x3f6b, 0x4e71, { 0x9a, 0x2c, 0x7d, 0x14, 0xb6, 0xe0, 0xc3, 0xa9 }
};

STATIC UINT32  mCpuDvfsDiag[10];
STATIC UINT64  mCpuDvfsDoorbell;

STATIC
BOOLEAN
CpuDvfsFinish (
  IN UINT32  Stage
  )
{
  mCpuDvfsDiag[0] = 1;
  mCpuDvfsDiag[1] = Stage;
  gRT->SetVariable (
         L"CpuDvfsDiag",
         &mCpuDvfsDiagGuid,
         EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
         sizeof (mCpuDvfsDiag),
         mCpuDvfsDiag
         );

  mCpuDvfsReady = (Stage == CPU_DVFS_STAGE_INSTALLED) ? 1 : 0;
  return mCpuDvfsReady == 1;
}

STATIC
BOOLEAN
CpuDvfsReady (
  VOID
  )
{
  ARM_SMC_ARGS  Args;
  UINT32        Big0;
  UINT32        Big1;
  UINTN         Wait;

  if (mCpuDvfsReady >= 0) {
    return mCpuDvfsReady == 1;
  }

  if (!FixedPcdGetBool (PcdAcpiCpuDvfsSupported)) {
    mCpuDvfsReady = 0;
    return FALSE;
  }

  if (PcdGet8 (PcdAcpiCpuDvfs) == 0) {
    DEBUG ((DEBUG_INFO, "AcpiPlatform: CPU frequency scaling off in setup\n"));
    return CpuDvfsFinish (CPU_DVFS_STAGE_OFF);
  }

  Big0 = CpuDvfsBigRegulator (SCMI_CLK_CPUB01);
  Big1 = CpuDvfsBigRegulator (SCMI_CLK_CPUB23);
  if ((Big0 == 0) || (Big1 == 0)) {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: CPU DVFS: no CPUB01/CPUB23 regulator in PcdRk860xRegulatorTags\n"));
    return CpuDvfsFinish (CPU_DVFS_STAGE_NO_REGS);
  }

  ZeroMem (&Args, sizeof (Args));
  Args.Arg0 = RK_SIP_CPPC_ENABLE;
  Args.Arg1 = Big0;
  Args.Arg2 = Big1;
  Args.Arg3 = FixedPcdGet32 (PcdAcpiCpuDvfsLitRk806Id);
  ArmCallSmc (&Args);
  mCpuDvfsDiag[2] = (UINT32)Args.Arg0;

  if (Args.Arg0 != 0) {
    DEBUG ((DEBUG_WARN, "AcpiPlatform: CPU DVFS: BL31 says 0x%lx, tables not installed\n", Args.Arg0));
    return CpuDvfsFinish (CPU_DVFS_STAGE_ENABLE_FAIL);
  }

  mCpuDvfsDiag[3]  = (UINT32)Args.Arg1;
  mCpuDvfsDiag[4]  = (UINT32)Args.Arg3;
  mCpuDvfsDoorbell = Args.Arg3;

  if ((Args.Arg1 != RK3588_CPPC_PCC_BASE) || (Args.Arg2 != RK3588_CPPC_PCC_SIZE) ||
      ((Args.Arg3 != RK3588_CPPC_DOORBELL) && (Args.Arg3 != RK3588_CPPC_DOORBELL_CMD)))
  {
    DEBUG ((
      DEBUG_ERROR,
      "AcpiPlatform: CPU DVFS: BL31 serves PCC at 0x%lx+0x%lx, doorbell 0x%lx, not what the tables say; not installed\n",
      Args.Arg1,
      Args.Arg2,
      Args.Arg3
      ));
    return CpuDvfsFinish (CPU_DVFS_STAGE_MISMATCH);
  }

  //
  // Ring the doorbell once, the way the OS will, and ask BL31 whether its
  // interrupt arrived.  The PCC command field is 0 (Read), so BL31 only
  // brings its counters up to date.  No interrupt, no tables: Windows would
  // otherwise time out on its first PCC command and turn CPPC off anyway.
  //
  ZeroMem (&Args, sizeof (Args));
  Args.Arg0 = RK_SIP_CPPC_STATUS;
  ArmCallSmc (&Args);
  if (Args.Arg0 != 0) {
    return CpuDvfsFinish (CPU_DVFS_STAGE_ENABLE_FAIL);
  }

  mCpuDvfsDiag[5] = (UINT32)Args.Arg2 & 0xFFFF;
  mCpuDvfsDiag[6] = (UINT32)Args.Arg1;

  //
  // 2, not the 1 the OS writes: the last value in the register (Cppc.asl
  // zone TZCG) then tells whether the OS's own doorbell write landed.
  //
  MmioWrite32 ((UINTN)mCpuDvfsDoorbell, 2);
  for (Wait = 0; Wait < 20; Wait++) {
    gBS->Stall (100);
    ZeroMem (&Args, sizeof (Args));
    Args.Arg0 = RK_SIP_CPPC_STATUS;
    ArmCallSmc (&Args);
    if ((Args.Arg0 == 0) && ((UINT32)Args.Arg1 != mCpuDvfsDiag[6])) {
      break;
    }
  }

  mCpuDvfsDiag[7] = (UINT32)Args.Arg1;
  mCpuDvfsDiag[8] = (UINT32)Args.Arg3;
  mCpuDvfsDiag[9] = (UINT32)(Args.Arg2 >> 32);

  if ((Args.Arg0 != 0) || ((UINT32)Args.Arg1 == mCpuDvfsDiag[6])) {
    DEBUG ((
      DEBUG_ERROR,
      "AcpiPlatform: CPU DVFS: a doorbell write to 0x%lx did not reach BL31 (probe 0x%x); not installed\n",
      mCpuDvfsDoorbell,
      mCpuDvfsDiag[5]
      ));
    return CpuDvfsFinish (CPU_DVFS_STAGE_NO_IRQ);
  }

  DEBUG ((
    DEBUG_INFO,
    "AcpiPlatform: CPU DVFS on (big0 0x%x, big1 0x%x, doorbell 0x%lx), installing RKCPPC and PCCT\n",
    Big0,
    Big1,
    mCpuDvfsDoorbell
    ));
  return CpuDvfsFinish (CPU_DVFS_STAGE_INSTALLED);
}

//
// The PCCT's doorbell is the register BL31 found to raise its interrupt.
//
#define PCCT_DOORBELL_ADDRESS_OFFSET  \
  (sizeof (EFI_ACPI_6_5_PLATFORM_COMMUNICATION_CHANNEL_TABLE_HEADER) + \
   OFFSET_OF (EFI_ACPI_6_5_PCCT_SUBSPACE_1_HW_REDUCED_COMMUNICATIONS, DoorbellRegister) + \
   OFFSET_OF (EFI_ACPI_6_5_GENERIC_ADDRESS_STRUCTURE, Address))

STATIC
UINTN
FanModeOnPoint (
  IN UINT8  Mode
  )
{
  switch (Mode) {
    case ACPI_FAN_MODE_PERFORMANCE:
      return 2732 + 500;  // 50.0 C
    case ACPI_FAN_MODE_QUIET:
      return 2732 + 700;  // 70.0 C
    default:
      return 2732 + 600;  // 60.0 C, Balanced
  }
}

STATIC
BOOLEAN
EFIAPI
AcpiTableCheck (
  IN EFI_ACPI_DESCRIPTION_HEADER  *AcpiHeader
  )
{
  UINT8  FanMode;

  if (AcpiHeader->Signature == EFI_ACPI_6_3_FIRMWARE_ACPI_CONTROL_STRUCTURE_SIGNATURE) {
    if (!FixedPcdGetBool (PcdAcpiHibernateSupported) || (PcdGet8 (PcdAcpiHibernate) == 0)) {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: hibernation off in setup or unsupported here, FACS not installed\n"));
      return FALSE;
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: hibernation on, installing the FACS\n"));
    return TRUE;
  }

  if (AcpiHeader->Signature == EFI_ACPI_3_0_WATCHDOG_ACTION_TABLE_SIGNATURE) {
    if (!FixedPcdGetBool (PcdHwWatchdogSupported) || (PcdGet8 (PcdHwWatchdog) == 0)) {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: hardware watchdog off in setup or unsupported here, WDAT not installed\n"));
      return FALSE;
    }

    return WatchdogPrepareWdat (AcpiHeader);
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_5_PLATFORM_COMMUNICATIONS_CHANNEL_TABLE_SIGNATURE) ||
      ((AcpiHeader->Signature == EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
       (AcpiHeader->OemTableId == CPPC_SSDT_OEM_TABLE_ID)))
  {
    if (!CpuDvfsReady ()) {
      return FALSE;
    }

    if (AcpiHeader->Signature == EFI_ACPI_6_5_PLATFORM_COMMUNICATIONS_CHANNEL_TABLE_SIGNATURE) {
      if (AcpiHeader->Length < PCCT_DOORBELL_ADDRESS_OFFSET + sizeof (UINT64)) {
        return FALSE;
      }

      WriteUnaligned64 ((UINT64 *)((UINT8 *)AcpiHeader + PCCT_DOORBELL_ADDRESS_OFFSET), mCpuDvfsDoorbell);
    }

    return TRUE;
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
      (AcpiHeader->OemTableId == GPU_SSDT_OEM_TABLE_ID))
  {
    if (!FixedPcdGetBool (PcdAcpiGpuSupported) || (PcdGet8 (PcdAcpiGpu) != ACPI_GPU_ON)) {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: GPU off in setup or unsupported here, its SSDT not installed\n"));
      return FALSE;
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: GPU on, installing its SSDT\n"));
    return TRUE;
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
      (AcpiHeader->OemTableId == NPU_SSDT_OEM_TABLE_ID))
  {
    if (!FixedPcdGetBool (PcdAcpiNpuSupported) || (PcdGet8 (PcdAcpiNpu) == 0)) {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: NPU off in setup or unsupported here, its SSDT not installed\n"));
      return FALSE;
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: NPU on, installing its SSDT\n"));
    return TRUE;
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
      (AcpiHeader->OemTableId == VDEC_SSDT_OEM_TABLE_ID))
  {
    if (!FixedPcdGetBool (PcdAcpiVdecSupported) || (PcdGet8 (PcdAcpiVdec) == 0)) {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: video decoder off in setup or unsupported here, its SSDT not installed\n"));
      return FALSE;
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: video decoder on, installing its SSDT\n"));
    return TRUE;
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
      (AcpiHeader->OemTableId == GPU_COOL_SSDT_OEM_TABLE_ID))
  {
    //
    // It names \_SB.GPU0, which only the GPU SSDT has.
    //
    if (!FixedPcdGetBool (PcdAcpiGpuCoolingSupported) || (PcdGet8 (PcdAcpiGpuCooling) == 0) ||
        !FixedPcdGetBool (PcdAcpiGpuSupported) || (PcdGet8 (PcdAcpiGpu) != ACPI_GPU_ON))
    {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: GPU passive cooling off in setup or unsupported here, its SSDT not installed\n"));
      return FALSE;
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: GPU passive cooling on, installing its SSDT\n"));
    return TRUE;
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
      (AcpiHeader->OemTableId == VENC_SSDT_OEM_TABLE_ID))
  {
    if (!FixedPcdGetBool (PcdAcpiVencSupported) || (PcdGet8 (PcdAcpiVenc) == 0)) {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: video encoder off in setup or unsupported here, its SSDT not installed\n"));
      return FALSE;
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: video encoder on, installing its SSDT\n"));
    return TRUE;
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
      (AcpiHeader->OemTableId == SDIO_SSDT_OEM_TABLE_ID))
  {
    if (!FixedPcdGetBool (PcdAcpiSdioWifiSupported) || (PcdGet8 (PcdAcpiSdioWifi) == 0)) {
      DEBUG ((DEBUG_INFO, "AcpiPlatform: SDIO Wi-Fi off in setup or unsupported here, its SSDT not installed\n"));
      return FALSE;
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: SDIO Wi-Fi on, installing its SSDT\n"));
    return TRUE;
  }

  if ((AcpiHeader->Signature != EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) ||
      (AcpiHeader->OemTableId != FAN_SSDT_OEM_TABLE_ID))
  {
    return TRUE;
  }

  if (!FixedPcdGetBool (PcdAcpiFanControlSupported)) {
    return FALSE;
  }

  FanMode = PcdGet8 (PcdAcpiFanControl);
  if ((FanMode == ACPI_FAN_MODE_ALWAYS_ON) || (FanMode == ACPI_FAN_MODE_OFF) ||
      (FanMode > ACPI_FAN_MODE_MAX))
  {
    DEBUG ((DEBUG_INFO, "AcpiPlatform: fan mode %u, fan SSDT not installed\n", FanMode));
    return FALSE;
  }

  if (AcpiUpdateSdtNameInteger (AcpiHeader, "FTON", FanModeOnPoint (FanMode)) != EFI_SUCCESS) {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: fan SSDT has no FTON to patch, not installed\n"));
    return FALSE;
  }

  DEBUG ((
    DEBUG_INFO,
    "AcpiPlatform: fan mode %u, installing the fan SSDT (on at %u.0 C)\n",
    FanMode,
    (UINT32)(FanModeOnPoint (FanMode) - 2732) / 10
    ));
  return TRUE;
}

//
// The installed copy of the GPU SSDT, for the fixups at ExitBootServices.
//
STATIC
VOID
AcpiFindGpuSsdt (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_ACPI_DESCRIPTION_HEADER  *Table;
  UINTN                        TableIndex;
  UINTN                        TableKey;

  TableIndex = 0;
  while (TRUE) {
    Status = AcpiLocateTableBySignature (
               mAcpiSdtProtocol,
               EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE,
               &TableIndex,
               &Table,
               &TableKey
               );
    if (EFI_ERROR (Status)) {
      return;
    }

    if (Table->OemTableId == GPU_SSDT_OEM_TABLE_ID) {
      mGpuSsdtTable = Table;
      return;
    }
  }
}

STATIC
VOID
EFIAPI
NotifyEndOfDxeEvent (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS       Status;
  UINTN            TableKey;
  UINTN            TableIndex;
  EFI_ACPI_HANDLE  TableHandle;

  Status = gBS->LocateProtocol (
                  &gEfiAcpiSdtProtocolGuid,
                  NULL,
                  (VOID **)&mAcpiSdtProtocol
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: Couldn't locate gEfiAcpiSdtProtocolGuid! Status=%r\n", Status));
    return;
  }

  Status = LocateAndInstallAcpiFromFvConditional (&mAcpiTableFile, AcpiTableCheck);
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_WARN,
      "AcpiPlatform: Failed to install firmware ACPI as config table. Status=%r\n",
      Status
      ));
  }

  AcpiFindGpuSsdt ();

  TableIndex = 0;
  Status     = AcpiLocateTableBySignature (
                 mAcpiSdtProtocol,
                 EFI_ACPI_6_3_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE,
                 &TableIndex,
                 &mDsdtTable,
                 &TableKey
                 );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: Couldn't locate ACPI DSDT table!\n", __func__));
    return;
  }

  Status = mAcpiSdtProtocol->OpenSdt (TableKey, &TableHandle);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: Couldn't open ACPI DSDT table!\n", __func__));
    mAcpiSdtProtocol->Close (TableHandle);
    return;
  }

  AcpiDsdtFixupStatus (mAcpiSdtProtocol, TableHandle);

  mAcpiSdtProtocol->Close (TableHandle);
}

STATIC
EFI_STATUS
EFIAPI
AcpiFixupPcieEcam (
  IN EXIT_BOOT_SERVICES_OS_TYPE  OsType
  )
{
  EFI_STATUS                   Status;
  UINTN                        Index;
  RK3588_MCFG_TABLE            *McfgTable;
  EFI_ACPI_DESCRIPTION_HEADER  *FadtTable;
  UINTN                        TableKey;
  UINT32                       PcieEcamMode;
  UINT8                        PcieBusMin;
  UINT8                        PcieBusMax;
  BOOLEAN                      PcieBusOffset;
  BOOLEAN                      McfgDeviceFiltering;
  BOOLEAN                      McfgSplitConfigSpaces;

  Index  = 0;
  Status = AcpiLocateTableBySignature (
             mAcpiSdtProtocol,
             EFI_ACPI_6_4_PCI_EXPRESS_MEMORY_MAPPED_CONFIGURATION_SPACE_BASE_ADDRESS_DESCRIPTION_TABLE_SIGNATURE,
             &Index,
             (EFI_ACPI_DESCRIPTION_HEADER **)&McfgTable,
             &TableKey
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "AcpiPlatform: Couldn't locate ACPI MCFG table! Status=%r\n",
      Status
      ));
    return Status;
  }

  PcieEcamMode = PcdGet32 (PcdAcpiPcieEcamCompatMode);

  if (PcieEcamMode == ACPI_PCIE_ECAM_COMPAT_MODE_AUTO) {
    switch (OsType) {
      case ExitBootServicesOsWindows:
        PcieEcamMode = ACPI_PCIE_ECAM_COMPAT_MODE_NXPMX6;
        break;
      case ExitBootServicesOsLinux:
        PcieEcamMode = ACPI_PCIE_ECAM_COMPAT_MODE_GRAVITON;
        break;
      default:
        PcieEcamMode = ACPI_PCIE_ECAM_COMPAT_MODE_SINGLE_DEV;
        break;
    }
  }

  switch (PcieEcamMode) {
    case ACPI_PCIE_ECAM_COMPAT_MODE_NXPMX6:
      //
      // This workaround ought to filter duplicate devices on the primary
      // and secondary buses, but it appears that recent Windows versions
      // only do so for bus numbers 0 and 1.
      // Not all segments start at bus 0 anymore, since they need to be made
      // distinct to the SMMU & ITS (see Rk3588Pcie.h). However, these features
      // can't be enabled in Windows anyway, so we'll disable the bus offset and
      // let it reassign bus numbers from 0.
      // It's possible to enable PcieBusOffset by disabling McfgDeviceFiltering,
      // but this will hide the root port and may cause the system to lock-up
      // with certain endpoints that have broken CFG0 filtering.
      //
      PcieBusOffset         = FALSE;
      McfgDeviceFiltering   = !PcieBusOffset;
      McfgSplitConfigSpaces = TRUE;

      Index  = 0;
      Status = AcpiLocateTableBySignature (
                 mAcpiSdtProtocol,
                 EFI_ACPI_6_3_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE,
                 &Index,
                 &FadtTable,
                 &TableKey
                 );
      if (EFI_ERROR (Status)) {
        DEBUG ((
          DEBUG_ERROR,
          "AcpiPlatform: Couldn't locate ACPI FADT table! Status=%r\n",
          Status
          ));
        return Status;
      }

      CopyMem (FadtTable->OemId, "NXPMX6", sizeof (FadtTable->OemId));
      AcpiUpdateChecksum ((UINT8 *)FadtTable, FadtTable->Length);
      break;

    case ACPI_PCIE_ECAM_COMPAT_MODE_GRAVITON:
      PcieBusOffset         = TRUE;
      McfgDeviceFiltering   = TRUE;
      McfgSplitConfigSpaces = FALSE;

      CopyMem (McfgTable->Header.Header.OemId, "AMAZON", sizeof (McfgTable->Header.Header.OemId));
      McfgTable->Header.Header.OemTableId = SIGNATURE_64 ('G', 'R', 'A', 'V', 'I', 'T', 'O', 'N');
      break;

    default: // ACPI_PCIE_ECAM_COMPAT_MODE_SINGLE_DEV
      PcieBusOffset         = TRUE;
      McfgDeviceFiltering   = FALSE;
      McfgSplitConfigSpaces = FALSE;
      break;
  }

  PcieBusMin = 0;
  PcieBusMax = PCIE_BUS_COUNT - 1;

  if (!McfgDeviceFiltering) {
    //
    // Skip the primary bus as it only spans a single function (root port)
    // and the remaining DBI region has to be filtered out.
    //
    PcieBusMin = 1;

    if (!McfgSplitConfigSpaces) {
      //
      // It's not possible to have more than a single bus due to the
      // the device offset workaround below.
      //
      PcieBusMax = PcieBusMin;
    }
  }

  for (Index = 0; Index < NUM_PCIE_CONTROLLER; Index++) {
    McfgTable->ConfigSpaces[0][Index].PciSegmentGroupNumber = Index;
    McfgTable->ConfigSpaces[0][Index].BaseAddress           = PCIE_CFG_BASE (Index) + PCIE_BUS_BASE_OFFSET (Index);
    McfgTable->ConfigSpaces[0][Index].StartBusNumber        = PcieBusMin;
    McfgTable->ConfigSpaces[0][Index].EndBusNumber          = PcieBusMax;

    if (PcieBusOffset) {
      McfgTable->ConfigSpaces[0][Index].BaseAddress    -= PCIE_BUS_BASE_OFFSET (Index);
      McfgTable->ConfigSpaces[0][Index].StartBusNumber += PCIE_BUS_BASE (Index);
      McfgTable->ConfigSpaces[0][Index].EndBusNumber   += PCIE_BUS_BASE (Index);
    }

    if (McfgSplitConfigSpaces) {
      McfgTable->ConfigSpaces[1][Index].PciSegmentGroupNumber = McfgTable->ConfigSpaces[0][Index].PciSegmentGroupNumber;
      McfgTable->ConfigSpaces[1][Index].StartBusNumber        = McfgTable->ConfigSpaces[0][Index].StartBusNumber;

      if (McfgDeviceFiltering) {
        //
        // The OS is expected to filter devices on the primary and secondary
        // buses, so we can expose the root port in this entry (primary bus)
        // and remaining buses in the first entry.
        //
        McfgTable->ConfigSpaces[1][Index].BaseAddress  = PCIE_DBI_BASE (Index);
        McfgTable->ConfigSpaces[1][Index].EndBusNumber = McfgTable->ConfigSpaces[1][Index].StartBusNumber;

        McfgTable->ConfigSpaces[0][Index].StartBusNumber += 1;
      } else {
        //
        // The OS will not filter devices on any bus, so we can't expose
        // the root port. Use this entry for buses following secondary and
        // limit the first entry to the secondary bus only, so the device
        // offset workaround below can work.
        //
        McfgTable->ConfigSpaces[1][Index].BaseAddress     = McfgTable->ConfigSpaces[0][Index].BaseAddress;
        McfgTable->ConfigSpaces[1][Index].StartBusNumber += 1;
        McfgTable->ConfigSpaces[1][Index].EndBusNumber    = McfgTable->ConfigSpaces[0][Index].EndBusNumber;

        McfgTable->ConfigSpaces[0][Index].EndBusNumber = McfgTable->ConfigSpaces[0][Index].StartBusNumber;
      }
    }

    if (!McfgDeviceFiltering &&
        ((PcdGet32 (PcdPcieEcamCompliantSegmentsMask) & (1 << Index)) == 0))
    {
      McfgTable->ConfigSpaces[0][Index].BaseAddress += 0x8000;
    }
  }

  if (!McfgSplitConfigSpaces) {
    McfgTable->Header.Header.Length = OFFSET_OF (RK3588_MCFG_TABLE, ConfigSpaces[1]);
  }

  AcpiUpdateChecksum ((UINT8 *)McfgTable, McfgTable->Header.Header.Length);

  AcpiUpdateSdtNameInteger (mDsdtTable, "PBMI", PcieBusMin);
  AcpiUpdateSdtNameInteger (mDsdtTable, "PBMA", PcieBusMax);
  AcpiUpdateSdtNameInteger (mDsdtTable, "PBOF", PcieBusOffset);

  return EFI_SUCCESS;
}

//
// Thermal.asl: TSEN tells the zones they may read the TSADC data registers,
// TCRT is their _CRT.  The state is read only: RK3588Dxe (Tsadc.c) owns
// the TSADC, and the clock, reset and AUTO_EN bits below are the ones it
// sets (mainline clk-rk3588.c, rst-rk3588.c, rockchip_thermal.c).
//
// TSDV hands the zones to the temperature sensor driver, only for Windows and
// only with "Thermal Sensor Driver" on: a zone that depends on a device
// without a driver does not start and loses its _CRT.
//
#define TSADC_CRU_CLKGATE_CON12  0xFD7C0830
#define TSADC_CRU_SOFTRST_CON12  0xFD7C0A30
#define  TSADC_CRU_BITS          (BIT0 | BIT1)    // PCLK_TSADC, CLK_TSADC
#define TSADC_AUTO_CON           0xFEC00004
#define  TSADC_AUTO_EN           BIT0

STATIC
BOOLEAN
TsadcSampling (
  VOID
  )
{
  return ((MmioRead32 (TSADC_CRU_CLKGATE_CON12) & TSADC_CRU_BITS) == 0) &&
         ((MmioRead32 (TSADC_CRU_SOFTRST_CON12) & TSADC_CRU_BITS) == 0) &&
         ((MmioRead32 (TSADC_AUTO_CON) & TSADC_AUTO_EN) != 0);
}

STATIC
VOID
AcpiFixupThermal (
  IN EXIT_BOOT_SERVICES_OS_TYPE  OsType
  )
{
  BOOLEAN  Sampling;
  UINT32   TshutTemp;

  Sampling = TsadcSampling ();

  if (AcpiUpdateSdtNameInteger (mDsdtTable, "TSEN", Sampling ? 1 : 0) != EFI_SUCCESS) {
    return;     // no thermal zones on this board
  }

  //
  // _CRT 5 C below the hardware shutdown, so the OS shuts down first.
  //
  TshutTemp = FixedPcdGet32 (PcdTsadcTshutTemp);
  if (TshutTemp > 5000) {
    AcpiUpdateSdtNameInteger (mDsdtTable, "TCRT", 2732 + (TshutTemp - 5000) / 100);
  }

  if (FixedPcdGetBool (PcdAcpiThermalSensorSupported) && (PcdGet8 (PcdAcpiThermalSensor) != 0) &&
      (OsType == ExitBootServicesOsWindows) &&
      (AcpiUpdateSdtNameInteger (mDsdtTable, "TSDV", 1) == EFI_SUCCESS))
  {
    DEBUG ((DEBUG_INFO, "AcpiPlatform: TSDV = 1, thermal zones read through the sensor driver\n"));
  }

  DEBUG ((DEBUG_INFO, "AcpiPlatform: thermal zones %a\n", Sampling ? "read the TSADC" : "off (TSADC not sampling)"));
}

//
// The backlight of the DSI panel the OS is handed, found at ReadyToBoot
// (it needs a handle buffer, which ExitBootServices does not allow) and
// published at ExitBootServices with the other ACPI fixups.
//
STATIC UINT32  mBacklightPwm;
STATIC UINT8   mBacklightPercent;

STATIC
VOID
AcpiFindBacklight (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_HANDLE                   *Handles;
  UINTN                        Count;
  UINTN                        Index;
  ROCKCHIP_DSI_PANEL_PROTOCOL  *Panel;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gRockchipDsiPanelProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gRockchipDsiPanelProtocolGuid, (VOID **)&Panel);
    if (EFI_ERROR (Status) || !Panel->GopPrimary) {
      continue;
    }

    DEBUG ((
      DEBUG_INFO,
      "AcpiPlatform: DSI%u panel is the primary output, backlight PWM 0x%x at %u%%%a\n",
      Panel->DsiId,
      Panel->BacklightPwm,
      Panel->BacklightPercent,
      ((Panel->BacklightPwm != 0) && (Panel->BacklightPercent != 0)) ? ", handed to the OS" : ", not described to the OS"
      ));
    if ((Panel->BacklightPwm != 0) && (Panel->BacklightPercent != 0)) {
      mBacklightPwm     = Panel->BacklightPwm;
      mBacklightPercent = Panel->BacklightPercent;
    }

    break;
  }

  FreePool (Handles);
}

//
// \_SB.GPU0._STA = 0 (Gpu.asl) unless RK3588Dxe (Gpu.c) left the GPU usable:
// PD_GPU on and out of idle (mainline pm-domains.c rk3588_pmu, repair status
// bit 1, idle bit 0), its clocks ungated (clk-rk3588.c CLKGATE_CON(66)) and
// the TSADC sampling with the GPU channel's shutdown routed to the CRU
// (rockchip_thermal.c TSADCV3_HSHUT_CRU_INT_EN bit 5).  Reads only.
//
// Also 0 for Linux when there is a device tree: RK3588Dxe (OsHandover.c) then
// switches the GPU off again, after this has run.
//
#define PMU_IDLE_STATUS          0xFD8D8120
#define  PD_GPU_IDLE             BIT0
#define PMU_REPAIR_STATUS        0xFD8D8290
#define  PD_GPU_REPAIR           BIT1
#define GPU_CRU_CLKGATE_CON66    0xFD7C0908
#define  GPU_CRU_BITS            (BIT1 | BIT4 | BIT6 | BIT7)
#define TSADC_HSHUT_CRU_INT_EN   0xFEC0001C
#define  TSADC_CHANNEL_GPU       BIT5

STATIC
VOID
AcpiFixupGpu (
  IN EXIT_BOOT_SERVICES_OS_TYPE  OsType
  )
{
  BOOLEAN  Powered;
  BOOLEAN  Guarded;

  if (mGpuSsdtTable == NULL) {
    return;
  }

  Powered = ((OsType != ExitBootServicesOsLinux) ||
             ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_FDT) == 0)) &&
            ((MmioRead32 (PMU_REPAIR_STATUS) & PD_GPU_REPAIR) != 0) &&
            ((MmioRead32 (PMU_IDLE_STATUS) & PD_GPU_IDLE) == 0) &&
            ((MmioRead32 (GPU_CRU_CLKGATE_CON66) & GPU_CRU_BITS) == 0);
  Guarded = TsadcSampling () &&
            ((MmioRead32 (TSADC_HSHUT_CRU_INT_EN) & TSADC_CHANNEL_GPU) != 0);

  if (!Powered || !Guarded) {
    AcpiUpdateSdtNameInteger (mGpuSsdtTable, "_STA", 0);
    DEBUG ((
      DEBUG_ERROR,
      "AcpiPlatform: GPU0 hidden from the OS (GPU %a, thermal shutdown %a)\n",
      Powered ? "on" : "not on",
      Guarded ? "armed" : "not armed"
      ));
  }
}

//
// \_SB.GPU0.BLPA = the channel, BLPR = 1 (Gpu.asl): GPU0's _CRS then
// carries the backlight PWM channel, and the display driver reports the
// screen as an internal panel with brightness.  Without the GPU's SSDT
// there is nothing to publish.
//
STATIC
VOID
AcpiPublishBacklight (
  VOID
  )
{
  if ((mBacklightPwm == 0) || (mGpuSsdtTable == NULL)) {
    return;
  }

  if ((AcpiUpdateSdtNameInteger (mGpuSsdtTable, "BLPA", mBacklightPwm) == EFI_SUCCESS) &&
      (AcpiUpdateSdtNameInteger (mGpuSsdtTable, "BLPR", 1) == EFI_SUCCESS))
  {
    DEBUG ((DEBUG_INFO, "AcpiPlatform: GPU0.BLPR = 1, backlight PWM 0x%x at %u%% handed to the OS\n", mBacklightPwm, mBacklightPercent));
  }
}

//
// The xHC of USB3 OTG0 behind a managed USB-C port.  With 4-lane DisplayPort
// UsbDpPhyDxe disables its USB 3 port in USB_GRF_USB3OTG0_CON1.  Windows'
// usbxhci.sys refuses a controller with a Supported Protocol capability
// whose ports are not all within 1..MaxPorts (xHCI specification, 7.2), so
// make the same check and hide XHC0 (XH0P, Usb3Host0.asl) if it would fail.
// The registers are read only with the USB 3 port disabled.
//
#define XHC0_BASE              0xFC000000
#define XHC0_SIZE              0x100000
#define XHC_HCSPARAMS1         0x04
#define XHC_HCCPARAMS1         0x10
#define XHC_EXT_CAP_PROTOCOL   2
#define XHC_EXT_CAP_MAX        64
#define USB_GRF_USB3OTG0_CON1  0xFD5AC01C
#define  PIPE_CLK_SEL_UTMI     BIT7

STATIC
BOOLEAN
Xhc0PortsConsistent (
  VOID
  )
{
  UINT32   Params;
  UINT32   MaxPorts;
  UINT32   Offset;
  UINT32   Next;
  UINT32   Cap;
  UINT32   Ports;
  UINT32   First;
  UINT32   Count;
  UINTN    Index;
  BOOLEAN  Found;
  BOOLEAN  Good;

  Params = MmioRead32 (XHC0_BASE + XHC_HCSPARAMS1);
  Offset = (MmioRead32 (XHC0_BASE + XHC_HCCPARAMS1) >> 16) * sizeof (UINT32);
  if ((Params == 0) || (Params == MAX_UINT32) || (Offset == 0)) {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: XHC0: HCSPARAMS1 0x%08x, xECP 0x%x\n", Params, Offset));
    return FALSE;
  }

  MaxPorts = Params >> 24;
  Found    = FALSE;
  Good     = TRUE;
  for (Index = 0; (Index < XHC_EXT_CAP_MAX) && (Offset < XHC0_SIZE - 0x10); Index++) {
    Cap = MmioRead32 (XHC0_BASE + Offset);
    if ((Cap & 0xFF) == XHC_EXT_CAP_PROTOCOL) {
      Ports = MmioRead32 (XHC0_BASE + Offset + 8);
      First = Ports & 0xFF;
      Count = (Ports >> 8) & 0xFF;
      Found = TRUE;
      if ((First == 0) || (Count == 0) || (First + Count - 1 > MaxPorts)) {
        Good = FALSE;
      }

      DEBUG ((
        DEBUG_INFO,
        "AcpiPlatform: XHC0: MaxPorts %u, USB %u protocol: first port %u, count %u\n",
        MaxPorts,
        Cap >> 24,
        First,
        Count
        ));
    }

    Next = (Cap >> 8) & 0xFF;
    if (Next == 0) {
      break;
    }

    Offset += Next * sizeof (UINT32);
  }

  return Found && Good;
}

STATIC
VOID
AcpiFixupUsbcXhci (
  VOID
  )
{
  UINT32   Con1;
  BOOLEAN  Usable;

  if (!FixedPcdGetBool (PcdUsbcDpSupported) || (PcdGet8 (PcdUsbcDp) == 0)) {
    return;
  }

  Con1 = MmioRead32 (USB_GRF_USB3OTG0_CON1) & 0xFFFF;
  if ((Con1 & PIPE_CLK_SEL_UTMI) == 0) {
    return;     // USB 3 is on
  }

  Usable = Xhc0PortsConsistent ();
  if (!Usable) {
    AcpiUpdateSdtNameInteger (mDsdtTable, "XH0P", 0);
  }

  DEBUG ((
    DEBUG_INFO,
    "AcpiPlatform: XHC0: USB 3 port off (CON1 0x%04x), %a\n",
    Con1,
    Usable ? "USB 2 left to the OS" : "Windows would not start it, hidden"
    ));
}

/**
  "NVMe in Windows" off: hide the root complex of each NVMe drive.  Windows'
  own NVMe driver stops the machine here; this is for a Windows without
  rk3xnvme11 of woa-rockchip.  UEFI and Linux still have the drive.
**/
STATIC
VOID
AcpiHideNvme (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT32      Segments;
  UINTN       Index;
  CHAR8       Name[] = "PHD0";

  Segments = PcieNvmeSegments ();
  for (Index = 0; Index < NUM_PCIE_CONTROLLER; Index++) {
    if ((Segments & (1U << Index)) != 0) {
      Name[3] = (CHAR8)('0' + Index);
      Status  = AcpiUpdateSdtNameInteger (mDsdtTable, Name, 1);
      DEBUG ((DEBUG_INFO, "AcpiPlatform: NVMe drive on PCIe segment %u hidden from Windows: %r\n", (UINT32)Index, Status));
    }
  }
}

STATIC
VOID
CpuDvfsGiveBack (
  VOID
  )
{
  ARM_SMC_ARGS  Args;

  ZeroMem (&Args, sizeof (Args));
  Args.Arg0 = RK_SIP_CPPC_DISABLE;
  ArmCallSmc (&Args);
  DEBUG ((DEBUG_INFO, "AcpiPlatform: CPU DVFS given back to the OS: 0x%lx\n", Args.Arg0));
}

STATIC
VOID
EFIAPI
AcpiPlatformExitBootServicesOsHandler (
  IN EXIT_BOOT_SERVICES_OS_CONTEXT  *Context
  )
{
  EXIT_BOOT_SERVICES_OS_TYPE  OsType = Context->OsType;

  //
  // Linux takes the device tree whenever there is one.  It then does its own
  // CPU DVFS and needs the timer BL31 polls for PCC commands with.
  //
  if ((OsType == ExitBootServicesOsLinux) && (mCpuDvfsReady >= 0) &&
      ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_FDT) != 0))
  {
    CpuDvfsGiveBack ();
  }

  if ((mAcpiSdtProtocol == NULL) || (mDsdtTable == NULL)) {
    return;
  }

  //
  // Hide EHCI PNP ID for Windows to avoid binding to the inbox driver,
  // which by default uses atomics on uncached memory and would crash
  // the system.
  //
  if (OsType == ExitBootServicesOsWindows) {
    AcpiUpdateSdtNameInteger (mDsdtTable, "EHID", 0);

    //
    // Windows only: Linux skips a protocol capability it cannot use.
    //
    AcpiFixupUsbcXhci ();

    if (PcdGet8 (PcdAcpiHideNvme) != 0) {
      AcpiHideNvme ();
    }
  }

  //
  // If the boot device is SDMMC, mark the slot as non-removable.
  // This allows Windows to create a page file on it.
  //
  if (mIsSdmmcBoot) {
    AcpiUpdateSdtNameInteger (mDsdtTable, "SDRM", 0);
  }

  //
  // Emmc.asl: let the OS driver run the eMMC in HS200.
  //
  if (FixedPcdGetBool (PcdAcpiEmmcHs200Supported) && (PcdGet8 (PcdAcpiEmmcHs200) == 1)) {
    AcpiUpdateSdtNameInteger (mDsdtTable, "EHS2", 1);
  }

  AcpiFixupPcieEcam (OsType);

  AcpiFixupThermal (OsType);

  AcpiFixupGpu (OsType);

  //
  // "Windows ..., no graphics driver (once)" in the list of systems.  Windows
  // then keeps the firmware's picture with its basic display driver: the
  // framebuffer is EfiRuntimeServicesData, and the VOP2, its clocks and the
  // outputs are left running at ExitBootServices.  With the setup option off
  // there is no GPU SSDT at all.
  //
  if ((OsType == ExitBootServicesOsWindows) && (mGpuSsdtTable != NULL) && PcdGetBool (PcdAcpiGpuHideOnce)) {
    AcpiUpdateSdtNameInteger (mGpuSsdtTable, "_STA", 0);
    DEBUG ((DEBUG_INFO, "AcpiPlatform: Windows graphics driver off for this start: GPU0 hidden\n"));
  }

  AcpiPublishBacklight ();

  if (mGpuSsdtTable != NULL) {
    AcpiUpdateChecksum ((UINT8 *)mGpuSsdtTable, mGpuSsdtTable->Length);
  }

  AcpiUpdateChecksum ((UINT8 *)mDsdtTable, mDsdtTable->Length);
}

STATIC
BOOLEAN
IsDeviceSdmmc (
  IN EFI_HANDLE  Handle
  )
{
  EFI_STATUS                         Status;
  EFI_DEVICE_PATH_PROTOCOL           *DevicePath;
  EFI_HANDLE                         DeviceHandle;
  NON_DISCOVERABLE_DEVICE            *Device;
  EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR  *Descriptor;

  DevicePath = DevicePathFromHandle (Handle);

  if (  (DevicePath == NULL)
     || (DevicePath->Type != HARDWARE_DEVICE_PATH)
     || (DevicePath->SubType != HW_VENDOR_DP))
  {
    return FALSE;
  }

  Status = gBS->LocateDevicePath (
                  &gEdkiiNonDiscoverableDeviceProtocolGuid,
                  &DevicePath,
                  &DeviceHandle
                  );
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  Status = gBS->HandleProtocol (
                  DeviceHandle,
                  &gEdkiiNonDiscoverableDeviceProtocolGuid,
                  (VOID **)&Device
                  );
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  Descriptor = &Device->Resources[0];

  if ((Descriptor->Desc != ACPI_ADDRESS_SPACE_DESCRIPTOR) ||
      (Descriptor->ResType != ACPI_ADDRESS_SPACE_TYPE_MEM))
  {
    return FALSE;
  }

  return Descriptor->AddrRangeMin == PcdGet32 (PcdRkSdmmcBaseAddress);
}

STATIC  VOID  *mLoadedImageEventRegistration;

STATIC
VOID
EFIAPI
NotifyLoadedImage (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                 Status;
  EFI_HANDLE                 *Handles;
  UINTN                      HandleCount;
  EFI_LOADED_IMAGE_PROTOCOL  *LoadedImage;

  while (TRUE) {
    Status = gBS->LocateHandleBuffer (
                    ByRegisterNotify,
                    NULL,
                    mLoadedImageEventRegistration,
                    &HandleCount,
                    &Handles
                    );
    if (EFI_ERROR (Status)) {
      if (Status != EFI_NOT_FOUND) {
        DEBUG ((
          DEBUG_ERROR,
          "AcpiPlatform: Failed to locate gEfiLoadedImageProtocolGuid. Status=%r\n",
          Status
          ));
      }

      break;
    }

    ASSERT (HandleCount == 1);

    Status = gBS->HandleProtocol (
                    Handles[0],
                    &gEfiLoadedImageProtocolGuid,
                    (VOID **)&LoadedImage
                    );
    FreePool (Handles);
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "AcpiPlatform: Failed to get gEfiLoadedImageProtocolGuid. Status=%r\n",
        Status
        ));
      break;
    }

    if (LoadedImage->DeviceHandle == NULL) {
      continue;
    }

    //
    // If the last image was loaded from SDMMC, then assume that's
    // the boot device.
    //
    mIsSdmmcBoot = IsDeviceSdmmc (LoadedImage->DeviceHandle);
  }
}

STATIC
VOID
EFIAPI
NotifyReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);

  AcpiFindBacklight ();

  EfiCreateProtocolNotifyEvent (
    &gEfiLoadedImageProtocolGuid,
    TPL_CALLBACK,
    NotifyLoadedImage,
    NULL,
    &mLoadedImageEventRegistration
    );
}

EFI_STATUS
EFIAPI
AcpiPlatformDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                             Status;
  EFI_EVENT                              Event;
  EXIT_BOOT_SERVICES_OS_NOTIFY_PROTOCOL  *ExitBootServicesOsNotify;

  if ((PcdGet32 (PcdConfigTableMode) & CONFIG_TABLE_MODE_ACPI) == 0) {
    DEBUG ((DEBUG_WARN, "AcpiPlatform: ACPI support is disabled by the settings.\n"));
    return EFI_UNSUPPORTED;
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,                  // Type
                  TPL_CALLBACK,                       // NotifyTpl
                  NotifyEndOfDxeEvent,                // NotifyFunction
                  NULL,                               // NotifyContext
                  &gEfiEndOfDxeEventGroupGuid,        // EventGroup
                  &Event                              // Event
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,                  // Type
                  TPL_CALLBACK,                       // NotifyTpl
                  NotifyReadyToBoot,                  // NotifyFunction
                  NULL,                               // NotifyContext
                  &gEfiEventReadyToBootGuid,          // EventGroup
                  &Event                              // Event
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->LocateProtocol (
                  &gExitBootServicesOsNotifyProtocolGuid,
                  NULL,
                  (VOID **)&ExitBootServicesOsNotify
                  );
  ASSERT_EFI_ERROR (Status);
  if (!EFI_ERROR (Status)) {
    Status = ExitBootServicesOsNotify->RegisterHandler (
                                         ExitBootServicesOsNotify,
                                         AcpiPlatformExitBootServicesOsHandler
                                         );
    ASSERT_EFI_ERROR (Status);
  }

  return EFI_SUCCESS;
}
