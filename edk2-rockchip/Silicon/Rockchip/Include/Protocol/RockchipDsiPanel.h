/** @file
*
*  Copyright (c) 2024, Mario Bălănică <mariobalanica02@gmail.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
*
**/

#ifndef _ROCKCHIP_DSI_PANEL_PROTOCOL_H_
#define _ROCKCHIP_DSI_PANEL_PROTOCOL_H_

#include <Library/RockchipDisplayLib.h>
#include <Library/drm_mipi_dsi.h>

#define ROCKCHIP_DSI_PANEL_PROTOCOL_GUID   \
    { 0xb4bcf881, 0xc8b3, 0x46d7, { 0xaf, 0xbe, 0x5a, 0x2d, 0x94, 0x9d, 0x93, 0xc3 } }

typedef struct _ROCKCHIP_DSI_PANEL_PROTOCOL ROCKCHIP_DSI_PANEL_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *ROCKCHIP_DSI_PANEL_PREPARE)(
  IN ROCKCHIP_DSI_PANEL_PROTOCOL          *This
  );

struct _ROCKCHIP_DSI_PANEL_PROTOCOL {
  UINT32                        DsiId;
  UINT32                        DsiLaneRate;
  UINT32                        DsiLanes;
  UINT32                        DsiFlags;
  UINT32                        DsiFormat;
  BOOLEAN                       DscEnable;
  BOOLEAN                       CPhyEnable;
  BOOLEAN                       ScramblingEnable;
  UINT32                        SliceWidth;
  UINT32                        SliceHeight;
  UINT32                        VersionMajor;
  UINT32                        VersionMinor;

  UINT8                         *InitSequence;
  UINT32                        InitSequenceLength;

  DISPLAY_MODE                  NativeMode;

  ROCKCHIP_DSI_PANEL_PREPARE    Prepare;
  //
  // Optional.  Says whether the panel is attached: EFI_SUCCESS if it is,
  // EFI_NOT_FOUND if it is not.  Without it the panel counts as attached.
  // A DSI link cannot answer this itself; a board that can tell some other
  // way (the touch controller on the screen's other ribbon) supplies it.
  //
  ROCKCHIP_DSI_PANEL_PREPARE    Detect;
  //
  // How the panel is mounted: the clockwise rotation, in degrees, that the
  // firmware applies to its own drawing when this panel is the primary
  // display and "Screen Rotation" is Default (0, 90, 180 or 270).  An OS
  // still gets the panel's native scan.
  //
  UINT16                        Rotation;
  //
  // Set by the panel's Detect when the screen's touch controller answered:
  // the I2C bus and 7-bit address it answered on.  TouchI2cAddress is 0
  // when there is none.
  //
  UINT8                         TouchI2cBus;
  UINT8                         TouchI2cAddress;
  //
  // Set by LcdGraphicsOutputDxe: TRUE when this panel is the primary
  // display, the one the GOP draws on.  A touch driver uses that panel's
  // touch controller.
  //
  BOOLEAN                       GopPrimary;
  //
  // Set by LcdGraphicsOutputDxe on the primary panel every time it changes
  // the GOP's geometry: the clockwise rotation (0, 90, 180, 270) of the
  // picture on the panel right now.  0 while an OS loader or an
  // application from a disk runs.  A touch driver maps its coordinates
  // with it, from the same state the GOP draws with.
  //
  UINT16                        CurrentRotation;
  //
  // Set by the panel's Prepare once it lit the backlight: the physical
  // address of the PWM channel's registers that drive it, and the level it
  // was lit at, in percent.  0 while the backlight is off, and on a panel
  // whose backlight the firmware does not drive.  The ACPI driver hands the
  // channel to the OS's display driver (Gpu.asl, BLPR) when this panel is
  // the GOP's primary output.
  //
  UINT32                        BacklightPwm;
  UINT8                         BacklightPercent;
};

extern EFI_GUID  gRockchipDsiPanelProtocolGuid;

#endif // _ROCKCHIP_DSI_PANEL_PROTOCOL_H_
