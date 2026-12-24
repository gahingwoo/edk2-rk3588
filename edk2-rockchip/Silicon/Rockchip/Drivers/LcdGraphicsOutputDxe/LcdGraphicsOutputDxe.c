/** @file
  This file implements the Graphics Output protocol for Arm platforms

  Copyright (c) 2011 - 2020, Arm Limited. All rights reserved.<BR>
  Copyright (c) 2022 Rockchip Electronics Co. Ltd.
  Copyright (c) 2023-2025, Mario Bălănică <mariobalanica02@gmail.com>

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <PiDxe.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/DrmModes.h>
#include <Library/MediaBusFormat.h>

#include <Guid/GlobalVariable.h>

#include <Protocol/FirmwareVolume2.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/RockchipDsiPanel.h>

#include "LcdGraphicsOutputDxe.h"
#include "BgrtNative.h"
#include "DisplayPolicy.h"

STATIC EFI_CPU_ARCH_PROTOCOL  *mCpu;

//
// The GOP once it is installed, for the hot-plug handler.
//
STATIC LCD_INSTANCE  *mInstance;

//
// Rotation of the firmware's own drawing.
//
// The setting (PcdDisplayRotation, "Screen Rotation" in setup):
//   0    Default: a DSI panel's own mounting rotation (the Rotation field of
//        its panel protocol), nothing on HDMI or DP
//   1    None
//   90, 180, 270   clockwise
//
// A rotated GOP reports the picture's dimensions (swapped for 90 and 270)
// and offers Blt only, because the framebuffer keeps the panel's native
// scan.  That suits the firmware's menus and nothing that writes the
// framebuffer itself: Windows, Linux's efifb, GRUB.  So the rotation is
// taken off around every application that does not come from the firmware
// volume (LcdGraphicsStartImage) and put back if it returns; the OS gets
// the native framebuffer.  The firmware's own applications (the menus, the
// Shell) draw through Blt and stay rotated.  Same as edk2-rk3576 does for
// the TaishanPi 3M.
//
STATIC UINT32                        mPrimaryOutputIf;
STATIC ROCKCHIP_DSI_PANEL_PROTOCOL   *mPrimaryPanel;
STATIC BOOLEAN          mRotationEnded;
STATIC BOOLEAN          mRotationKnown;
STATIC UINT16           mRotation;
STATIC EFI_IMAGE_START  mOriginalStartImage;
STATIC BOOLEAN          mLogoDue;     // ReadyToBoot has come, its image has not started

/**
  The panel protocol of the DSI host the primary display is on, or NULL
  when the primary display is not a DSI panel.
**/
STATIC
ROCKCHIP_DSI_PANEL_PROTOCOL *
LcdGraphicsPrimaryPanel (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_HANDLE                   *Handles;
  UINTN                        Count;
  UINTN                        Index;
  ROCKCHIP_DSI_PANEL_PROTOCOL  *Panel;
  ROCKCHIP_DSI_PANEL_PROTOCOL  *Found;
  UINT32                       DsiId;

  if ((mPrimaryOutputIf & VOP_OUTPUT_IF_MIPI0) != 0) {
    DsiId = 0;
  } else if ((mPrimaryOutputIf & VOP_OUTPUT_IF_MIPI1) != 0) {
    DsiId = 1;
  } else {
    return NULL;
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gRockchipDsiPanelProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return NULL;
  }

  Found = NULL;
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gRockchipDsiPanelProtocolGuid, (VOID **)&Panel);
    if (!EFI_ERROR (Status) && (Panel->DsiId == DsiId)) {
      Found = Panel;
      break;
    }
  }

  FreePool (Handles);
  return Found;
}

STATIC
UINT16
LcdGraphicsPanelRotation (
  VOID
  )
{
  ROCKCHIP_DSI_PANEL_PROTOCOL  *Panel;

  Panel = LcdGraphicsPrimaryPanel ();
  return (Panel != NULL) ? Panel->Rotation : 0;
}

UINT16
LcdGraphicsEffectiveRotation (
  VOID
  )
{
  UINT16  Rotation;

  if (mRotationEnded) {
    return 0;
  }

  //
  // Worked out once: the rotated Blt asks on every call, and neither the
  // setting nor the primary display changes without a reset.  Not before
  // the primary display is known, though.  GetSupportedDisplayModes takes
  // the rotation back when the turned picture would be too small.
  //
  if (mRotationKnown) {
    return mRotation;
  }

  Rotation = PcdGet16 (PcdDisplayRotation);
  if ((Rotation == 90) || (Rotation == 180) || (Rotation == 270)) {
    mRotation = Rotation;
  } else if (Rotation == 0) {
    mRotation = LcdGraphicsPanelRotation ();
    if ((mRotation != 90) && (mRotation != 180) && (mRotation != 270)) {
      mRotation = 0;
    }
  } else {
    mRotation = 0;
  }

  mRotationKnown = (mInstance != NULL) || (mPrimaryOutputIf != 0);
  return mRotation;
}

STATIC
UINT32
ConnectorKind (
  IN CONST DISPLAY_STATE  *DisplayState
  )
{
  switch (DisplayState->ConnectorState.Type) {
    case DRM_MODE_CONNECTOR_DSI:
      return DSP_DSI;
    case DRM_MODE_CONNECTOR_HDMIA:
      return DSP_HDMI;
    default:
      return DSP_OTHER;
  }
}

STATIC LCD_INSTANCE  mLcdTemplate = {
  LCD_INSTANCE_SIGNATURE,
  NULL,                                        // Handle
  {               // ModeInfo
    0,            // Version
    0,            // HorizontalResolution
    0,            // VerticalResolution
    PixelBltOnly, // PixelFormat
    { 0 },        // PixelInformation
    0,            // PixelsPerScanLine
  },
  {
    0,    // MaxMode;
    0,    // Mode;
    NULL, // Info;
    0,    // SizeOfInfo;
    0,    // FrameBufferBase;
    0     // FrameBufferSize;
  },
  {                       // Gop
    LcdGraphicsQueryMode, // QueryMode
    LcdGraphicsSetMode,   // SetMode
    LcdGraphicsBlt,       // Blt
    NULL                  // *Mode
  },
  { // DevicePath
    {
      {
        HARDWARE_DEVICE_PATH,                  HW_VENDOR_DP,
        {
          (UINT8)(sizeof (VENDOR_DEVICE_PATH)),
          (UINT8)((sizeof (VENDOR_DEVICE_PATH)) >> 8)
        },
      },
      // Hardware Device Path for Lcd
      EFI_CALLER_ID_GUID // Use the driver's GUID
    },

    {
      END_DEVICE_PATH_TYPE,
      END_ENTIRE_DEVICE_PATH_SUBTYPE,
      {
        sizeof (EFI_DEVICE_PATH_PROTOCOL),
        0
      }
    }
  },
  { 0 },                                       // DisplayStates
  0,                                           // DisplayStatesCount
  NULL,                                        // DisplayModes
};

STATIC
EFI_STATUS
PrepareDisplays (
  IN LCD_INSTANCE  *Instance
  )
{
  EFI_STATUS                                 Status;
  ROCKCHIP_CRTC_PROTOCOL                     *Crtc;
  UINTN                                      ConnectorCount;
  EFI_HANDLE                                 *ConnectorHandles = NULL;
  DISPLAY_CONNECTORS_PRIORITY_VARSTORE_DATA  *ConnectorsPriority;
  ROCKCHIP_CONNECTOR_PROTOCOL                *Connector;
  UINTN                                      ConnectorIndex;
  UINTN                                      Index;
  DISPLAY_STATE                              *DisplayState;
  CONNECTOR_STATE                            *ConnectorState;
  CRTC_STATE                                 *CrtcState;

  Status = gBS->LocateProtocol (
                  &gRockchipCrtcProtocolGuid,
                  NULL,
                  (VOID **)&Crtc
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: Failed to locate gRockchipCrtcProtocolGuid. Status=%r\n",
      __func__,
      Status
      ));
    return Status;
  }

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gRockchipConnectorProtocolGuid,
                  NULL,
                  &ConnectorCount,
                  &ConnectorHandles
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: Failed to locate gRockchipConnectorProtocolGuid. Status=%r\n",
      __func__,
      Status
      ));
    return Status;
  }

  ConnectorsPriority = PcdGetPtr (PcdDisplayConnectorsPriority);
  if (ConnectorsPriority == NULL) {
    ASSERT (FALSE);
    Status = EFI_INVALID_PARAMETER;
    goto Exit;
  }

  Instance->DisplayStatesCount = PcdGetSize (PcdDisplayConnectors) / sizeof (UINT32);
  ASSERT (Instance->DisplayStatesCount <= VOP_OUTPUT_IF_NUMS);

  for (ConnectorIndex = 0; ConnectorIndex < ConnectorCount; ConnectorIndex++) {
    Status = gBS->HandleProtocol (
                    ConnectorHandles[ConnectorIndex],
                    &gRockchipConnectorProtocolGuid,
                    (VOID **)&Connector
                    );
    if (EFI_ERROR (Status)) {
      ASSERT_EFI_ERROR (Status);
      continue;
    }

    DisplayState = AllocateZeroPool (sizeof (DISPLAY_STATE));
    if (DisplayState == NULL) {
      ASSERT (FALSE);
      Status = EFI_OUT_OF_RESOURCES;
      goto Exit;
    }

    ConnectorState = &DisplayState->ConnectorState;
    CrtcState      = &DisplayState->CrtcState;

    ConnectorState->Connector = (VOID *)Connector;
    CrtcState->Crtc           = (VOID *)Crtc;

    if (Connector->Preinit != NULL) {
      Status = Connector->Preinit (Connector, DisplayState);
      if (EFI_ERROR (Status)) {
        ASSERT_EFI_ERROR (Status);
        goto DiscardState;
      }
    }

    if (Connector->Init != NULL) {
      Status = Connector->Init (Connector, DisplayState);
      if (EFI_ERROR (Status)) {
        ASSERT_EFI_ERROR (Status);
        goto DiscardState;
      }
    } else if (Connector->Preinit == NULL) {
      ASSERT (FALSE);
      goto DiscardState;
    }

    for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
      if (ConnectorsPriority->Order[Index] == ConnectorState->OutputInterface) {
        Instance->DisplayStates[Index] = DisplayState;
        break;
      }
    }

    if (Index == Instance->DisplayStatesCount) {
      ASSERT (FALSE);
      goto DiscardState;
    }

    continue;

DiscardState:
    FreePool (DisplayState);
  }

  Status = EFI_SUCCESS;

Exit:
  if (EFI_ERROR (Status)) {
    for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
      if (Instance->DisplayStates[Index] != NULL) {
        FreePool (Instance->DisplayStates[Index]);
        Instance->DisplayStates[Index] = NULL;
      }
    }
  }

  if (ConnectorHandles != NULL) {
    FreePool (ConnectorHandles);
  }

  return Status;
}

STATIC
EFI_STATUS
DetectDisplays (
  IN  LCD_INSTANCE   *Instance,
  IN  BOOLEAN        ForceDetect,
  IN  BOOLEAN        DetectAll,
  OUT DISPLAY_STATE  **PrimaryDisplayState
  )
{
  EFI_STATUS                   Status;
  UINTN                        Index;
  UINTN                        NewCount;
  DISPLAY_STATE                *DisplayState;
  CONNECTOR_STATE              *ConnectorState;
  ROCKCHIP_CONNECTOR_PROTOCOL  *Connector;
  UINT32                       Found;
  UINT32                       Best;

  Best = DSP_NO_SINK;

  for (Index = 0, NewCount = 0; Index < Instance->DisplayStatesCount; Index++) {
    DisplayState = Instance->DisplayStates[Index];
    if (DisplayState == NULL) {
      continue;
    }

    ConnectorState = &DisplayState->ConnectorState;
    Connector      = (ROCKCHIP_CONNECTOR_PROTOCOL *)ConnectorState->Connector;

    if (Connector->Detect != NULL) {
      Status = Connector->Detect (Connector, DisplayState);
    } else {
      Status = EFI_SUCCESS; // Assume always connected.
    }

    DEBUG ((
      DEBUG_INFO,
      "%a: %a status: %r\n",
      __func__,
      GetVopOutputIfName (ConnectorState->OutputInterface),
      Status
      ));

    //
    // "Force Output" lights connectors without a sink, for monitors whose
    // hot-plug cannot be trusted.  A DSI connector that said "not found"
    // has a panel detection behind it that can (Detect in the panel
    // protocol): forcing it would only send a panel's init sequence into
    // an empty connector, so it is dropped like any other.
    //
    if (!EFI_ERROR (Status)) {
      Found = (Status == EFI_WARN_STALE_DATA) ? DSP_LOW_SINK : DSP_SINK;
      if (DspTakes (Best, Found)) {
        Best                 = Found;
        *PrimaryDisplayState = DisplayState;
      }
    } else if (!DspKeep (ConnectorKind (DisplayState), 0, ForceDetect)) {
      FreePool (DisplayState);
      Instance->DisplayStates[Index] = NULL;
      continue;
    }

    Instance->DisplayStates[NewCount++] = DisplayState;

    if ((Best == DSP_SINK) && !DetectAll) {
      break;
    }
  }

  Instance->DisplayStatesCount = NewCount;

  if (Instance->DisplayStatesCount == 0) {
    DEBUG ((DEBUG_ERROR, "%a: No displays found!\n", __func__));
    return EFI_NOT_FOUND;
  }

  if (*PrimaryDisplayState != NULL) {
    DEBUG ((
      DEBUG_INFO,
      "%a: Primary: %a\n",
      __func__,
      GetVopOutputIfName ((*PrimaryDisplayState)->ConnectorState.OutputInterface)
      ));
  }

  return EFI_SUCCESS;
}

//
// How long a first HDMI sink is waited for when nothing is connected, and how
// often an EDID is read.
//
#define LATE_SINK_WAIT_MS  1000
#define LATE_SINK_STEP_MS  200
#define EDID_TRIES         3
#define EDID_RETRY_MS      100

/**
  No connector had a sink.  A monitor may need a moment after a reset before
  it answers at all.  Wait for the first HDMI connector that has a sink, or
  NULL.
**/
STATIC
DISPLAY_STATE *
WaitForHdmiSink (
  IN LCD_INSTANCE  *Instance
  )
{
  ROCKCHIP_CONNECTOR_PROTOCOL  *Connector;
  DISPLAY_STATE                *DisplayState;
  UINTN                        Index;
  UINTN                        Ms;
  BOOLEAN                      Any;

  for (Ms = 0; Ms <= LATE_SINK_WAIT_MS; Ms += LATE_SINK_STEP_MS) {
    Any = FALSE;
    for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
      DisplayState = Instance->DisplayStates[Index];
      if (ConnectorKind (DisplayState) != DSP_HDMI) {
        continue;
      }

      Any       = TRUE;
      Connector = (ROCKCHIP_CONNECTOR_PROTOCOL *)DisplayState->ConnectorState.Connector;
      if ((Connector->Detect != NULL) && !EFI_ERROR (Connector->Detect (Connector, DisplayState))) {
        DEBUG ((
          DEBUG_INFO,
          "%a: %a has a sink after %u ms more\n",
          __func__,
          GetVopOutputIfName (DisplayState->ConnectorState.OutputInterface),
          (UINT32)Ms
          ));
        return DisplayState;
      }
    }

    if (!Any) {
      break;
    }

    gBS->Stall (LATE_SINK_STEP_MS * 1000);
  }

  DEBUG ((DEBUG_INFO, "%a: no HDMI sink\n", __func__));
  return NULL;
}

STATIC
EFI_STATUS
IdentifyDisplay (
  IN DISPLAY_STATE  *DisplayState
  )
{
  EFI_STATUS                   Status;
  CONNECTOR_STATE              *ConnectorState;
  ROCKCHIP_CONNECTOR_PROTOCOL  *Connector;
  UINTN                        Try;

  ConnectorState = &DisplayState->ConnectorState;
  Connector      = (ROCKCHIP_CONNECTOR_PROTOCOL *)ConnectorState->Connector;

  Status = EFI_UNSUPPORTED;

  //
  // Get predefined native mode.
  //
  if (Connector->GetTiming != NULL) {
    Status = Connector->GetTiming (Connector, DisplayState);
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: Failed to get predefined native mode. Status=%r\n",
        __func__,
        Status
        ));
      return Status;
    }
  }

  //
  // Get sink info from EDID.
  //
  if (Connector->GetEdid != NULL) {
    //
    // A monitor that is waking up may answer a moment later.
    //
    for (Try = 1; ; Try++) {
      Status = Connector->GetEdid (Connector, DisplayState);
      if (!EFI_ERROR (Status) || (Try == EDID_TRIES) || (ConnectorKind (DisplayState) != DSP_HDMI)) {
        break;
      }

      DEBUG ((DEBUG_WARN, "%a: EDID try %u: %r\n", __func__, (UINT32)Try, Status));
      gBS->Stall (EDID_RETRY_MS * 1000);
    }

    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: Failed to get EDID. Status=%r\n",
        __func__,
        Status
        ));
      if (Status == EFI_CRC_ERROR) {
        DEBUG ((DEBUG_INFO, "%a: ", __func__));
        DebugPrintEdid (ConnectorState->Edid);
      }

      return Status;
    }

    DEBUG ((DEBUG_INFO, "%a: ", __func__));
    DebugPrintEdid (ConnectorState->Edid);

    Status = EdidGetDisplaySinkInfo (ConnectorState);
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: Failed to get sink info from EDID. Status=%r\n",
        __func__,
        Status
        ));
    }
  }

  DEBUG ((DEBUG_INFO, "%a: Sink Info:\n", __func__));
  DebugPrintDisplaySinkInfo (&ConnectorState->SinkInfo, 2);

  return Status;
}

STATIC
EFI_STATUS
SetupDisplay (
  IN DISPLAY_STATE  *DisplayState
  )
{
  EFI_STATUS              Status;
  CRTC_STATE              *CrtcState;
  ROCKCHIP_CRTC_PROTOCOL  *Crtc;
  CONNECTOR_STATE         *ConnectorState;

  CrtcState      = &DisplayState->CrtcState;
  Crtc           = (ROCKCHIP_CRTC_PROTOCOL *)CrtcState->Crtc;
  ConnectorState = &DisplayState->ConnectorState;

  //
  // Only support CRTC port 2.
  //
  CrtcState->CrtcID             = 2;
  DisplayState->VpsConfigModeID = 1;

  //
  // Use RGB888_1X24 by default as it's the most compatible.
  // The connector could override this, but it may break other
  // sinks if the output is shared between multiple connectors.
  //
  ConnectorState->BusFormat = MEDIA_BUS_FMT_RGB888_1X24;

  Crtc->Vps[CrtcState->CrtcID].Enable     = TRUE;
  Crtc->Vps[CrtcState->CrtcID].OutputType = ConnectorState->Type;

  if (Crtc->Preinit != NULL) {
    Status = Crtc->Preinit (Crtc, DisplayState);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  DisplayState->IsEnable = TRUE;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
SetupAllDisplays (
  IN LCD_INSTANCE   *Instance,
  IN DISPLAY_STATE  *PrimaryDisplayState
  )
{
  EFI_STATUS     Status;
  UINTN          Index;
  DISPLAY_STATE  *DisplayState;

  for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
    DisplayState = Instance->DisplayStates[Index];
    if ((DisplayState == NULL) || DisplayState->IsEnable) {
      continue;
    }

    if (PrimaryDisplayState != NULL) {
      //
      // Clone primary display sink info.
      // This is a best effort to support multiple outputs on
      // a single CRTC port. All sinks are assumed to have more
      // or less the same capabilities.
      //
      CopyMem (
        &DisplayState->ConnectorState.SinkInfo,
        &PrimaryDisplayState->ConnectorState.SinkInfo,
        sizeof (DisplayState->ConnectorState.SinkInfo)
        );
    }

    Status = SetupDisplay (DisplayState);
    if (EFI_ERROR (Status)) {
      continue;
    }
  }

  return EFI_SUCCESS;
}

/**
  The porches and sync widths of a custom mode: the range the setup menu
  offers.  A stored mode can be older than the menu, or written by a tool.
**/
STATIC
BOOLEAN
IsCustomBlankingSupported (
  IN CONST DISPLAY_MODE  *Mode
  )
{
  UINTN   Index;
  UINT32  Horizontal[] = { Mode->HFrontPorch, Mode->HSync, Mode->HBackPorch };
  UINT32  Vertical[]   = { Mode->VFrontPorch, Mode->VSync, Mode->VBackPorch };

  for (Index = 0; Index < ARRAY_SIZE (Horizontal); Index++) {
    if ((Horizontal[Index] < VOP_HORIZONTAL_BLANK_MIN) ||
        (Horizontal[Index] > VOP_HORIZONTAL_BLANK_MAX) ||
        (Vertical[Index] < VOP_VERTICAL_BLANK_MIN) ||
        (Vertical[Index] > VOP_VERTICAL_BLANK_MAX))
    {
      return FALSE;
    }
  }

  return TRUE;
}

STATIC
EFI_STATUS
GetSupportedDisplayModes (
  IN LCD_INSTANCE   *Instance,
  IN DISPLAY_STATE  *DisplayState
  )
{
  UINT32                             Kind;
  UINT32                             Rotation;
  UINT32                             Source;
  CONST DISPLAY_MODE                 *Mode;
  DISPLAY_MODE_PRESET_VARSTORE_DATA  *ModePreset;
  DISPLAY_SINK_INFO                  *SinkInfo;

  //
  // Only expose a single mode to GOP.
  //
  Instance->Gop.Mode->MaxMode = 1;

  Instance->Gop.Mode->Mode = MAX_UINT32;

  Instance->DisplayModes = AllocateZeroPool (
                             sizeof (DISPLAY_MODE) *
                             Instance->Gop.Mode->MaxMode
                             );
  if (Instance->DisplayModes == NULL) {
    ASSERT (FALSE);
    return EFI_OUT_OF_RESOURCES;
  }

  Mode     = NULL;
  Kind     = ConnectorKind (DisplayState);
  SinkInfo = &DisplayState->ConnectorState.SinkInfo;

  ModePreset = PcdGetPtr (PcdDisplayModePreset);
  ASSERT (ModePreset != NULL);

  //
  // A DSI panel has the one mode its panel description gives; a preset
  // chosen for HDMI monitors would only garble it.
  //
  if (Kind == DSP_DSI) {
    DEBUG ((DEBUG_INFO, "%a: DSI panel, native mode\n", __func__));
    if (SinkInfo->PreferredMode.OscFreq != 0) {
      Mode = &SinkInfo->PreferredMode;
    }
  } else if (ModePreset != NULL) {
    if (ModePreset->Preset == DISPLAY_MODE_NATIVE) {
      DEBUG ((DEBUG_INFO, "%a: Native\n", __func__));
      if (SinkInfo->PreferredMode.OscFreq != 0) {
        Mode = &SinkInfo->PreferredMode;
      }
    } else if (ModePreset->Preset == DISPLAY_MODE_CUSTOM) {
      DEBUG ((DEBUG_INFO, "%a: Custom:\n", __func__));
      Mode = PcdGetPtr (PcdDisplayModeCustom);
      ASSERT (Mode != NULL);
      if (Mode != NULL) {
        DebugPrintDisplayMode (Mode, 2, TRUE, TRUE);

        if ((Mode->OscFreq < VOP_PIXEL_CLOCK_MIN) ||
            (Mode->OscFreq > VOP_PIXEL_CLOCK_MAX) ||
            (Mode->HActive < VOP_HORIZONTAL_RES_MIN) ||
            (Mode->HActive > VOP_HORIZONTAL_RES_MAX) ||
            (Mode->VActive < VOP_VERTICAL_RES_MIN) ||
            (Mode->VActive > VOP_VERTICAL_RES_MAX) ||
            !IsCustomBlankingSupported (Mode))
        {
          Mode = NULL;
          DEBUG ((DEBUG_ERROR, "%a: Custom mode unsupported!\n", __func__));
        }
      }
    } else if (ModePreset->Preset < GetPredefinedDisplayModesCount ()) {
      DEBUG ((DEBUG_INFO, "%a: Preset %u\n", __func__, ModePreset->Preset));
      Mode = GetPredefinedDisplayMode (ModePreset->Preset);
    } else {
      DEBUG ((
        DEBUG_ERROR,
        "%a: Invalid preferred mode: %u\n",
        __func__,
        ModePreset->Preset
        ));
    }
  }

  //
  // Never a mode the text console asserts on (DisplayPolicy.h).
  //
  Rotation = LcdGraphicsEffectiveRotation ();
  Source   = DspChooseMode (
               Kind,
               (Mode != NULL) ? Mode->HActive : 0,
               (Mode != NULL) ? Mode->VActive : 0,
               IsDisplayModeSupported (
                 &DisplayState->ConnectorState,
                 GetPredefinedDisplayMode (DISPLAY_MODE_1920_1080_60)
                 ),
               &Rotation
               );
  if (Source == DSP_MODE_NONE) {
    DEBUG ((DEBUG_ERROR, "%a: the panel has no mode the console can use, no GOP\n", __func__));
    return EFI_UNSUPPORTED;
  }

  if (Source != DSP_MODE_WANTED) {
    Mode = GetPredefinedDisplayMode (
             (Source == DSP_MODE_FALLBACK) ? DISPLAY_MODE_1920_1080_60 : DISPLAY_MODE_640_480_60
             );
    DEBUG ((
      DEBUG_WARN,
      "%a: No usable mode found! Falling back to %ux%u.\n",
      __func__,
      Mode->HActive,
      Mode->VActive
      ));
  }

  if (Rotation != mRotation) {
    DEBUG ((
      DEBUG_WARN,
      "%a: %ux%u is too small to be turned by %u, shown as it is\n",
      __func__,
      Mode->HActive,
      Mode->VActive,
      mRotation
      ));
    mRotation = (UINT16)Rotation;
  }

  CopyMem (&Instance->DisplayModes[0], Mode, sizeof (*Mode));

  return EFI_SUCCESS;
}

STATIC
VOID
LcdGraphicsOutputDestroy (
  IN LCD_INSTANCE  *Instance
  )
{
  UINTN  Index;

  if (Instance == NULL) {
    return;
  }

  if (Instance->Handle != NULL) {
    gBS->UninstallMultipleProtocolInterfaces (
           Instance->Handle,
           &gEfiGraphicsOutputProtocolGuid,
           &Instance->Gop,
           &gEfiDevicePathProtocolGuid,
           &Instance->DevicePath,
           NULL
           );
  }

  if (Instance->DisplayModes != NULL) {
    FreePool (Instance->DisplayModes);
  }

  for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
    if (Instance->DisplayStates[Index] != NULL) {
      FreePool (Instance->DisplayStates[Index]);
    }
  }

  FreePool (Instance);
}

STATIC
EFI_STATUS
EFIAPI
LcdGraphicsOutputInit (
  VOID
  )
{
  EFI_STATUS     Status;
  LCD_INSTANCE   *Instance = NULL;
  DISPLAY_STATE  *DisplayState;
  DISPLAY_STATE  *PrimaryDisplayState;
  BOOLEAN        ForceOutput;
  BOOLEAN        DuplicateOutput;

  Instance = AllocateCopyPool (sizeof (LCD_INSTANCE), &mLcdTemplate);
  if (Instance == NULL) {
    ASSERT (FALSE);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = PrepareDisplays (Instance);
  if (EFI_ERROR (Status)) {
    goto Exit;
  }

  ForceOutput     = PcdGetBool (PcdDisplayForceOutput);
  DuplicateOutput = PcdGetBool (PcdDisplayDuplicateOutput);

  PrimaryDisplayState = NULL;

  Status = DetectDisplays (
             Instance,
             ForceOutput,
             DuplicateOutput,
             &PrimaryDisplayState
             );
  if (EFI_ERROR (Status)) {
    goto Exit;
  }

  DisplayState = NULL;

  if ((PrimaryDisplayState == NULL) && ForceOutput) {
    PrimaryDisplayState = WaitForHdmiSink (Instance);
  }

  if (PrimaryDisplayState != NULL) {
    DisplayState = PrimaryDisplayState;

    IdentifyDisplay (PrimaryDisplayState);

    mPrimaryOutputIf = PrimaryDisplayState->ConnectorState.OutputInterface;

    //
    // Tell the panel it is the screen the GOP draws on, so that a touch
    // driver knows which touch controller goes with the picture.
    //
    {
      ROCKCHIP_DSI_PANEL_PROTOCOL  *Panel;

      Panel = LcdGraphicsPrimaryPanel ();
      if (Panel != NULL) {
        Panel->GopPrimary = TRUE;
        mPrimaryPanel     = Panel;
      }
    }
  } else if (ForceOutput) {
    UINT32  Kinds[VOP_OUTPUT_IF_NUMS];
    UINTN   Index;

    for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
      Kinds[Index] = ConnectorKind (Instance->DisplayStates[Index]);
    }

    DisplayState     = Instance->DisplayStates[DspForced (Kinds, (UINT32)Instance->DisplayStatesCount)];
    mPrimaryOutputIf = DisplayState->ConnectorState.OutputInterface;

    //
    // An HDMI sink may be there by now.  Without one the EDID read gives up
    // at once and the mode is the fallback.
    //
    if (ConnectorKind (DisplayState) == DSP_HDMI) {
      IdentifyDisplay (DisplayState);
    }

    DuplicateOutput = TRUE;
  }

  if (DisplayState == NULL) {
    ASSERT (FALSE);
    goto Exit;
  }

  Status = SetupDisplay (DisplayState);
  if (EFI_ERROR (Status)) {
    goto Exit;
  }

  if (DuplicateOutput) {
    SetupAllDisplays (Instance, DisplayState);
  }

  Instance->Gop.Mode  = &Instance->Mode;
  Instance->Mode.Info = &Instance->ModeInfo;

  Status = GetSupportedDisplayModes (Instance, DisplayState);
  if (EFI_ERROR (Status)) {
    goto Exit;
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Instance->Handle,
                  &gEfiGraphicsOutputProtocolGuid,
                  &Instance->Gop,
                  &gEfiDevicePathProtocolGuid,
                  &Instance->DevicePath,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: Failed to install GOP. Status=%r\n",
      __func__,
      Status
      ));
    goto Exit;
  }

  mInstance = Instance;

Exit:
  if (EFI_ERROR (Status)) {
    LcdGraphicsOutputDestroy (Instance);
  }

  return Status;
}

STATIC
EFI_STATUS
EnableDisplayState (
  IN DISPLAY_STATE         *DisplayState,
  IN DISPLAY_MODE          *Mode,
  IN EFI_PHYSICAL_ADDRESS  VramBaseAddress
  );

/**
  A DisplayPort connector may have come up after the GOP was set up (a
  monitor on USB-C, gRockchipDisplayHotplugEventGuid): each DisplayPort
  connector that is not lit, or whose sink came back, is detected again
  and, if a sink answers, lit with the GOP's current mode on the same CRTC
  port (as "Duplicate Output" would have).  HDMI and the others are left
  alone; a connector without a sink changes nothing.  Not before the GOP
  exists, nor when no display came up at boot (no GOP at all).
**/
STATIC
VOID
EFIAPI
LcdGraphicsOutputHotplug (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                   Status;
  LCD_INSTANCE                 *Instance;
  UINTN                        ConnectorCount;
  EFI_HANDLE                   *ConnectorHandles;
  ROCKCHIP_CONNECTOR_PROTOCOL  *Connector;
  ROCKCHIP_CRTC_PROTOCOL       *Crtc;
  DISPLAY_STATE                *DisplayState;
  UINTN                        ConnectorIndex;
  UINTN                        Index;
  BOOLEAN                      New;

  Instance = mInstance;
  if ((Instance == NULL) || (Instance->DisplayModes == NULL)) {
    return;
  }

  Status = gBS->LocateProtocol (&gRockchipCrtcProtocolGuid, NULL, (VOID **)&Crtc);
  if (EFI_ERROR (Status)) {
    return;
  }

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gRockchipConnectorProtocolGuid,
                  NULL,
                  &ConnectorCount,
                  &ConnectorHandles
                  );
  if (EFI_ERROR (Status)) {
    return;
  }

  for (ConnectorIndex = 0; ConnectorIndex < ConnectorCount; ConnectorIndex++) {
    Status = gBS->HandleProtocol (
                    ConnectorHandles[ConnectorIndex],
                    &gRockchipConnectorProtocolGuid,
                    (VOID **)&Connector
                    );
    if (EFI_ERROR (Status) || (Connector->Detect == NULL)) {
      continue;
    }

    DisplayState = NULL;
    for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
      if ((Instance->DisplayStates[Index] != NULL) &&
          (Instance->DisplayStates[Index]->ConnectorState.Connector == (VOID *)Connector))
      {
        DisplayState = Instance->DisplayStates[Index];
        break;
      }
    }

    New = (DisplayState == NULL);
    if (New) {
      if (Instance->DisplayStatesCount >= VOP_OUTPUT_IF_NUMS) {
        break;
      }

      DisplayState = AllocateZeroPool (sizeof (DISPLAY_STATE));
      if (DisplayState == NULL) {
        break;
      }

      DisplayState->ConnectorState.Connector = (VOID *)Connector;
      DisplayState->CrtcState.Crtc           = (VOID *)Crtc;
      if (Connector->Preinit != NULL) {
        Connector->Preinit (Connector, DisplayState);
      }
    }

    if (DisplayState->ConnectorState.Type != DRM_MODE_CONNECTOR_DisplayPort) {
      if (New) {
        FreePool (DisplayState);
      }

      continue;
    }

    //
    // Init again: the controller is reset and the PHY's DP side powered with
    // the lane mapping the USB-C port has now.
    //
    if (Connector->Init != NULL) {
      Connector->Init (Connector, DisplayState);
    }

    Status = Connector->Detect (Connector, DisplayState);
    DEBUG ((
      DEBUG_INFO,
      "%a: %a status: %r\n",
      __func__,
      GetVopOutputIfName (DisplayState->ConnectorState.OutputInterface),
      Status
      ));
    if (EFI_ERROR (Status)) {
      if (New) {
        FreePool (DisplayState);
      }

      continue;
    }

    IdentifyDisplay (DisplayState);

    if ((DisplayState->ConnectorState.MaxPixelClock != 0) &&
        (Instance->Gop.Mode->Mode < Instance->Gop.Mode->MaxMode) &&
        (Instance->DisplayModes[Instance->Gop.Mode->Mode].OscFreq > DisplayState->ConnectorState.MaxPixelClock))
    {
      DEBUG ((
        DEBUG_WARN,
        "%a: %a cannot carry the current %u kHz mode (link up to %u kHz), not lit\n",
        __func__,
        GetVopOutputIfName (DisplayState->ConnectorState.OutputInterface),
        Instance->DisplayModes[Instance->Gop.Mode->Mode].OscFreq,
        DisplayState->ConnectorState.MaxPixelClock
        ));
      if (New) {
        FreePool (DisplayState);
      }

      continue;
    }

    if (New) {
      Instance->DisplayStates[Instance->DisplayStatesCount++] = DisplayState;
    }

    if (!DisplayState->IsEnable) {
      Status = SetupDisplay (DisplayState);
      if (EFI_ERROR (Status)) {
        continue;
      }
    }

    if (Instance->Gop.Mode->Mode < Instance->Gop.Mode->MaxMode) {
      Status = EnableDisplayState (
                 DisplayState,
                 &Instance->DisplayModes[Instance->Gop.Mode->Mode],
                 Instance->Gop.Mode->FrameBufferBase
                 );
      DEBUG ((
        DEBUG_INFO,
        "%a: %a lit with the current %ux%u mode: %r\n",
        __func__,
        GetVopOutputIfName (DisplayState->ConnectorState.OutputInterface),
        Instance->Gop.Mode->Info->HorizontalResolution,
        Instance->Gop.Mode->Info->VerticalResolution,
        Status
        ));
    }
  }

  FreePool (ConnectorHandles);
}

STATIC
VOID
LcdGraphicsSetModeInfo (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  *Info,
  IN  CONST DISPLAY_MODE                    *DisplayMode,
  IN  BOOLEAN                               Update
  );

/**
  Make the GOP describe the screen for the rotation in force now, blank the
  screen, and let the console drivers bind again so that they pick the new
  geometry up.
**/
STATIC
VOID
LcdGraphicsApplyRotation (
  VOID
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop = &mInstance->Gop;

  LcdGraphicsSetModeInfo (Gop, Gop->Mode->Info, &mInstance->DisplayModes[Gop->Mode->Mode], TRUE);
  ZeroMem ((VOID *)(UINTN)Gop->Mode->FrameBufferBase, Gop->Mode->FrameBufferSize);

  gBS->DisconnectController (mInstance->Handle, NULL, NULL);
  gBS->ConnectController (mInstance->Handle, NULL, NULL, TRUE);
}

/**
  Whether the rotation has to come off for an image: an application (not a
  driver) that was not loaded from a firmware volume, i.e. an OS loader or
  something run from a disk, which may write the framebuffer directly.
**/
STATIC
BOOLEAN
LcdGraphicsImageWantsNativeScan (
  IN EFI_HANDLE  ImageHandle
  )
{
  EFI_LOADED_IMAGE_PROTOCOL  *Image;
  VOID                       *Fv;

  if (EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image))) {
    return FALSE;
  }

  if (Image->ImageCodeType != EfiLoaderCode) {
    return FALSE;
  }

  if ((Image->DeviceHandle != NULL) &&
      !EFI_ERROR (gBS->HandleProtocol (Image->DeviceHandle, &gEfiFirmwareVolume2ProtocolGuid, &Fv)))
  {
    return FALSE;
  }

  return TRUE;
}

/**
  gBS->StartImage, wrapped.

  The rotation is off while an OS loader or an application from a disk runs
  and back on when it returns (an application exits, a boot option fails and
  the boot manager comes up again).  There is no event for "the image came
  back", so the image is bracketed here; an OS that boots never returns.

  ReadyToBoot alone is not the test: the Shell is started as a boot option
  and has to stay rotated, and a loader started from the Shell is not
  announced at all and has to get the native framebuffer.
**/
STATIC
EFI_STATUS
EFIAPI
LcdGraphicsStartImage (
  IN  EFI_HANDLE  ImageHandle,
  OUT UINTN       *ExitDataSize,
  OUT CHAR16      **ExitData  OPTIONAL
  )
{
  EFI_STATUS  Status;
  BOOLEAN     Ended;
  BOOLEAN     Logo;

  Ended    = FALSE;
  Logo     = mLogoDue;
  mLogoDue = FALSE;
  if ((mInstance != NULL) && !mRotationEnded &&
      (mInstance->Gop.Mode->Mode < mInstance->Gop.Mode->MaxMode) &&
      (LcdGraphicsEffectiveRotation () != 0) &&
      LcdGraphicsImageWantsNativeScan (ImageHandle))
  {
    DEBUG ((DEBUG_INFO, "%a: rotation off for the image being started\n", __func__));
    mRotationEnded = TRUE;
    LcdGraphicsApplyRotation ();
    Ended = TRUE;
    if (Logo) {
      BgrtDrawNative (&mInstance->Gop);
    }
  }

  Status = mOriginalStartImage (ImageHandle, ExitDataSize, ExitData);

  if (Ended) {
    DEBUG ((DEBUG_INFO, "%a: image returned (%r), rotation back on\n", __func__, Status));
    mRotationEnded = FALSE;
    LcdGraphicsApplyRotation ();
  }

  return Status;
}

/**
  The boot manager starts a boot option next.  Only that image gets the logo,
  not one that is started from the Shell later.
**/
STATIC
VOID
EFIAPI
LcdGraphicsReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  mLogoDue = TRUE;
}

VOID
EFIAPI
LcdGraphicsOutputEndOfDxeEventHandler (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);

  LcdGraphicsOutputInit ();
}

EFI_STATUS
EFIAPI
LcdGraphicsOutputDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_EVENT   ReadyToBootEvent;
  EFI_EVENT   EndOfDxeEvent;
  EFI_EVENT   HotplugEvent;

  Status = gBS->LocateProtocol (
                  &gEfiCpuArchProtocolGuid,
                  NULL,
                  (VOID **)&mCpu
                  );
  if (EFI_ERROR (Status)) {
    ASSERT_EFI_ERROR (Status);
    return Status;
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  LcdGraphicsOutputEndOfDxeEventHandler,
                  NULL,
                  &gEfiEndOfDxeEventGroupGuid,
                  &EndOfDxeEvent
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  LcdGraphicsOutputHotplug,
                  NULL,
                  &gRockchipDisplayHotplugEventGuid,
                  &HotplugEvent
                  );
  ASSERT_EFI_ERROR (Status);

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  LcdGraphicsReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &ReadyToBootEvent
                  );
  ASSERT_EFI_ERROR (Status);

  //
  // Put the StartImage wrapper in the boot services table, and redo the
  // table's CRC.
  //
  {
    EFI_TPL  Tpl;

    Tpl                 = gBS->RaiseTPL (TPL_HIGH_LEVEL);
    mOriginalStartImage = gBS->StartImage;
    gBS->StartImage     = LcdGraphicsStartImage;
    gBS->Hdr.CRC32      = 0;
    gBS->CalculateCrc32 (gBS, gBS->Hdr.HeaderSize, &gBS->Hdr.CRC32);
    gBS->RestoreTPL (Tpl);
  }

  return Status;
}

STATIC
VOID
LcdGraphicsSetModeInfo (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  *Info,
  IN  CONST DISPLAY_MODE                    *DisplayMode,
  IN  BOOLEAN                               Update
  )
{
  UINT16  Rotation = LcdGraphicsEffectiveRotation ();

  This->Mode->Info->Version = 0;

  if ((Rotation == 90) || (Rotation == 270)) {
    //
    // Swap the reported resolution and only allow Blt operations.
    //
    Info->HorizontalResolution = DisplayMode->VActive;
    Info->VerticalResolution   = DisplayMode->HActive;
    Info->PixelFormat          = PixelBltOnly;
  } else {
    Info->HorizontalResolution = DisplayMode->HActive;
    Info->VerticalResolution   = DisplayMode->VActive;
    Info->PixelFormat          = (Rotation == 180) ? PixelBltOnly :
                                 PixelBlueGreenRedReserved8BitPerColor;
  }

  Info->PixelsPerScanLine = Info->HorizontalResolution;

  if (Update) {
    if (mPrimaryPanel != NULL) {
      mPrimaryPanel->CurrentRotation = Rotation;
    }

    DEBUG ((DEBUG_INFO, "%a: picture rotation now %u\n", __func__, Rotation));

    switch (Rotation) {
      case 90:
      case 180:
      case 270:
        This->Blt = LcdGraphicsBltRotated;
        break;

      default:
        This->Blt = LcdGraphicsBlt;

        if (Rotation != 0) {
          DEBUG ((DEBUG_ERROR, "%a: Unsupported rotation %u\n", __func__, Rotation));
          ASSERT (FALSE);
        }

        break;
    }
  }
}

EFI_STATUS
EFIAPI
LcdGraphicsQueryMode (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL           *This,
  IN UINT32                                 ModeNumber,
  OUT UINTN                                 *SizeOfInfo,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
  )
{
  LCD_INSTANCE  *Instance;
  DISPLAY_MODE  *Mode;

  if ((This == NULL) ||
      (Info == NULL) ||
      (SizeOfInfo == NULL) ||
      (ModeNumber >= This->Mode->MaxMode))
  {
    DEBUG ((
      DEBUG_ERROR,
      "%a: Invalid parameter! (ModeNumber=%d)\n",
      __func__,
      ModeNumber
      ));
    return EFI_INVALID_PARAMETER;
  }

  *Info = AllocateZeroPool (sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION));
  if (*Info == NULL) {
    ASSERT (FALSE);
    return EFI_OUT_OF_RESOURCES;
  }

  Instance = LCD_INSTANCE_FROM_GOP_THIS (This);
  Mode     = &Instance->DisplayModes[ModeNumber];

  *SizeOfInfo = sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);

  LcdGraphicsSetModeInfo (This, *Info, Mode, FALSE);

  return EFI_SUCCESS;
}

/**
  Program the CRTC and light one connector with Mode, scanning out of the
  framebuffer at VramBaseAddress.  SetMode does it for every enabled
  display; the hot-plug handler for one that came later.
**/
STATIC
EFI_STATUS
EnableDisplayState (
  IN DISPLAY_STATE         *DisplayState,
  IN DISPLAY_MODE          *Mode,
  IN EFI_PHYSICAL_ADDRESS  VramBaseAddress
  )
{
  EFI_STATUS                   Status;
  DRM_DISPLAY_MODE             *DrmMode;
  ROCKCHIP_CRTC_PROTOCOL       *Crtc;
  CRTC_STATE                   *CrtcState;
  ROCKCHIP_CONNECTOR_PROTOCOL  *Connector;
  CONNECTOR_STATE              *ConnectorState;

  Crtc           = (ROCKCHIP_CRTC_PROTOCOL *)DisplayState->CrtcState.Crtc;
  Connector      = (ROCKCHIP_CONNECTOR_PROTOCOL *)DisplayState->ConnectorState.Connector;
  CrtcState      = &DisplayState->CrtcState;
  ConnectorState = &DisplayState->ConnectorState;
  DrmMode        = &DisplayState->ConnectorState.DisplayMode;

  DisplayModeToDrm (Mode, DrmMode);
  ConnectorState->DisplayModeVic = Mode->Vic;

  DEBUG ((
    DEBUG_INFO,
    "%a: detailed mode clock %u kHz, flags[%x]\n"
    "          H: %04d %04d %04d %04d\n"
    "          V: %04d %04d %04d %04d\n"
    "      bus_format: %x\n",
    __func__,
    DrmMode->Clock,
    DrmMode->Flags,
    DrmMode->HDisplay,
    DrmMode->HSyncStart,
    DrmMode->HSyncEnd,
    DrmMode->HTotal,
    DrmMode->VDisplay,
    DrmMode->VSyncStart,
    DrmMode->VSyncEnd,
    DrmMode->VTotal,
    ConnectorState->BusFormat
    ));

  Status = DisplaySetCrtcInfo (DrmMode, CRTC_INTERLACE_HALVE_V);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Crtc->Init != NULL) {
    Status = Crtc->Init (Crtc, DisplayState);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  /* adapt to uefi display architecture */
  CrtcState->Format  = ROCKCHIP_FMT_ARGB8888;
  CrtcState->SrcW    = ConnectorState->DisplayMode.HDisplay;
  CrtcState->SrcH    = ConnectorState->DisplayMode.VDisplay;
  CrtcState->SrcX    = 0;
  CrtcState->SrcY    = 0;
  CrtcState->CrtcW   = ConnectorState->DisplayMode.HDisplay;
  CrtcState->CrtcH   = ConnectorState->DisplayMode.VDisplay;
  CrtcState->CrtcX   = 0;
  CrtcState->CrtcY   = 0;
  CrtcState->YMirror = 0;
  CrtcState->RBSwap  = 0;

  CrtcState->XVirtual   = ALIGN (CrtcState->SrcW * RK_BYTES_PER_PIXEL * 8, 32) >> 5;
  CrtcState->DMAAddress = (UINT32)VramBaseAddress;

  if (Crtc->SetPlane != NULL) {
    Crtc->SetPlane (Crtc, DisplayState);
  }

  if (Crtc->Enable != NULL) {
    Crtc->Enable (Crtc, DisplayState);
  }

  if (Connector->Enable != NULL) {
    Connector->Enable (Connector, DisplayState);
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
LcdGraphicsSetMode (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *This,
  IN UINT32                        ModeNumber
  )
{
  EFI_STATUS                     Status;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillColour;
  LCD_INSTANCE                   *Instance;
  EFI_PHYSICAL_ADDRESS           VramBaseAddress;
  UINTN                          VramSize;
  UINTN                          NumVramPages;
  UINTN                          NumPreviousVramPages;
  DISPLAY_MODE                   *Mode;
  DISPLAY_STATE                  *DisplayState;
  UINTN                          Index;

  Instance = LCD_INSTANCE_FROM_GOP_THIS (This);

  if (ModeNumber >= This->Mode->MaxMode) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: Unsupported mode number %d\n",
      __func__,
      ModeNumber
      ));
    Status = EFI_UNSUPPORTED;
    goto EXIT;
  }

  if (ModeNumber == This->Mode->Mode) {
    Status = EFI_SUCCESS;
    goto EXIT;
  }

  Mode = &Instance->DisplayModes[ModeNumber];

  VramBaseAddress = This->Mode->FrameBufferBase;

  VramSize = Mode->HActive * Mode->VActive * RK_BYTES_PER_PIXEL;

  NumVramPages         = EFI_SIZE_TO_PAGES (VramSize);
  NumPreviousVramPages = EFI_SIZE_TO_PAGES (This->Mode->FrameBufferSize);

  if (NumPreviousVramPages < NumVramPages) {
    if (NumPreviousVramPages != 0) {
      gBS->FreePages (VramBaseAddress, NumPreviousVramPages);
      This->Mode->FrameBufferSize = 0;
    }

    VramBaseAddress = SIZE_4GB - 1; // VOP2 only supports 32-bit addresses
    Status          = gBS->AllocatePages (
                             AllocateMaxAddress,
                             EfiRuntimeServicesData,
                             NumVramPages,
                             &VramBaseAddress
                             );
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: Could not allocate %u pages for mode %u: %r\n",
        __func__,
        NumVramPages,
        ModeNumber,
        Status
        ));
      return Status;
    }

    Status = mCpu->SetMemoryAttributes (
                     mCpu,
                     VramBaseAddress,
                     ALIGN_VALUE (VramSize, EFI_PAGE_SIZE),
                     EFI_MEMORY_WC
                     );
    if (EFI_ERROR (Status)) {
      DEBUG ((
        DEBUG_ERROR,
        "%a: Couldn't set framebuffer attributes: %r\n",
        __func__,
        Status
        ));
      goto EXIT;
    }
  }

  // Update the UEFI mode information
  LcdGraphicsSetModeInfo (This, This->Mode->Info, Mode, TRUE);

  Instance->Mode.SizeOfInfo = sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);

  This->Mode->FrameBufferBase = VramBaseAddress;
  This->Mode->FrameBufferSize = VramSize;

  // Last: a timer callback that looks at the mode must not see the new
  // number without its frame buffer.
  This->Mode->Mode = ModeNumber;

  // The UEFI spec requires that we now clear the visible portions of the
  // output display to black.

  // Set the fill colour to black
  SetMem (&FillColour, sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL), 0x0);

  // Fill the entire visible area with the same colour.
  Status = This->Blt (
                   This,
                   &FillColour,
                   EfiBltVideoFill,
                   0,
                   0,
                   0,
                   0,
                   This->Mode->Info->HorizontalResolution,
                   This->Mode->Info->VerticalResolution,
                   0
                   );

  for (Index = 0; Index < Instance->DisplayStatesCount; Index++) {
    DisplayState = Instance->DisplayStates[Index];
    if ((DisplayState == NULL) || !DisplayState->IsEnable) {
      continue;
    }

    Status = EnableDisplayState (DisplayState, Mode, VramBaseAddress);
    if (EFI_ERROR (Status)) {
      goto EXIT;
    }
  }

EXIT:
  return Status;
}

BOOLEAN
IsDisplayModeSupported (
  IN CONNECTOR_STATE     *ConnectorState,
  IN CONST DISPLAY_MODE  *DisplayMode
  )
{
  DISPLAY_SINK_INFO  *SinkInfo;

  SinkInfo = &ConnectorState->SinkInfo;

  // TODO: should query CRTC and connector instead.

  if ((DisplayMode->OscFreq < VOP_PIXEL_CLOCK_MIN) ||
      (DisplayMode->OscFreq > VOP_PIXEL_CLOCK_MAX) ||
      (DisplayMode->HActive < VOP_HORIZONTAL_RES_MIN) ||
      (DisplayMode->HActive > VOP_HORIZONTAL_RES_MAX) ||
      (DisplayMode->VActive < VOP_VERTICAL_RES_MIN) ||
      (DisplayMode->VActive > VOP_VERTICAL_RES_MAX))
  {
    return FALSE;
  }

  if ((ConnectorState->MaxPixelClock != 0) &&
      (DisplayMode->OscFreq > ConnectorState->MaxPixelClock))
  {
    return FALSE;
  }

  if (ConnectorState->Type == DRM_MODE_CONNECTOR_HDMIA) {
    if ((DisplayMode->OscFreq > 340000) &&
        (!SinkInfo->HdmiInfo.Hdmi20Supported ||
         SinkInfo->HdmiInfo.Hdmi20SpeedLimited ||
         !SinkInfo->HdmiInfo.ScdcSupported))
    {
      return FALSE;
    }
  }

  return TRUE;
}
