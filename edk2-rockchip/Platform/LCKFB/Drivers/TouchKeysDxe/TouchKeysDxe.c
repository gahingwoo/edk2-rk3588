/** @file
 *
 *  Touches on an LCKFB MIPI DSI screen as key strokes and as an absolute
 *  pointer.  Ported from edk2-rk3576 (TaishanPi 3M) for the TaishanPi 4M.
 *
 *  The firmware's menus only take keys: the stock form browser and boot
 *  manager do not look at pointer devices.  So this is a keyboard first.  A
 *  finger on the screen does what the four arrows, Enter and Esc do:
 *
 *    drag               an arrow key for every STEP pixels moved, in the
 *                       direction of the drag as the picture is turned
 *    tap                Enter
 *    long press         Esc
 *    two fingers        Esc
 *
 *  It is a console input device like any other, so an OS loader that reads
 *  keys from the firmware (GRUB, the Windows boot manager) gets them too.
 *  The same touches are also an EFI_ABSOLUTE_POINTER in the picture's
 *  coordinates (TouchTest uses it).
 *
 *  The on-screen keyboard (ExtrasPkg OnScreenKeyboardDxe, when the image has
 *  it) gets every touch report first.  A touch that starts on the keyboard
 *  or on its toggle key is the keyboard's, and makes no gesture here; every
 *  other touch is a gesture, exactly as without the keyboard.
 *
 *  Which controller: the one of the DSI panel the GOP draws on.  The
 *  panel's Detect (Tspi4mDsiPanel.c) has reset it and found it, and leaves
 *  its bus and address in the panel protocol (TouchI2cBus,
 *  TouchI2cAddress); LcdGraphicsOutputDxe marks that panel GopPrimary.
 *  This driver does not reset the chip again, so it stays at the address
 *  detection latched.  With HDMI as the display, or no screen, it does
 *  nothing.
 *
 *  The controller is a Goodix GT911/GT9271.  It is polled: status at 0x814E
 *  (bit 7 = a report is ready, low nibble = fingers down), the first
 *  finger's report at 0x814F (track id, X low, X high, Y low, Y high, ...),
 *  and 0x814E has to be written back to 0 after every report.  Coordinates
 *  are the panel's native ones (800 x 1280 for the 10.1 inch screen).
 *
 *  Windows gets the controller too, through the DSDT's \_SB.I2C5.TCH0 or
 *  \_SB.I2C6.TCH0 (RKCP9271, woa-rockchip's gt9271 driver): the one on the
 *  bus the controller answered on is made visible at ReadyToBoot, with the
 *  address it answered at.  With no screen, Windows sees no touch device.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Guid/ConsoleInDevice.h>
#include <Guid/EventGroup.h>
#include <IndustryStandard/Acpi.h>
#include <IndustryStandard/AcpiAml.h>
#include <Library/AcpiLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/DevicePathLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/AcpiSystemDescriptionTable.h>
#include <Protocol/DevicePath.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/I2cMaster.h>
#include <Protocol/RockchipDsiPanel.h>
#include <Protocol/RockchipI2cMasterProtocol.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextInEx.h>

#include "TouchKeys.h"

#define GT_REG_STATUS      0x814E
#define GT_REG_POINT0      0x814F
#define GT_REG_ID          0x8140
#define GT_REG_CONFIG      0x8047            // config version, then X max, Y max (LE), touch number, module_switch1
#define GT_REG_FW_VERSION  0x8144            // LE, after the 4-byte product ID
#define GT_X2Y             BIT3              // module_switch1: X and Y exchanged

#define POLL_100NS         (20 * 10000)      // 20 ms
#define STEP_PIXELS        70                // one arrow key per this much drag
#define TAP_SLOP_PIXELS    25                // movement still counted as a tap
#define LONG_PRESS_POLLS   35                // 0.7 s
#define KEY_QUEUE_SIZE     16
#define MAX_NOTIFY         64                // every hotkey and the Shell register here

typedef struct {
  UINTN                OperationCount;
  EFI_I2C_OPERATION    Operation[2];
} TOUCH_I2C_PACKET;

typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} TOUCH_DEVICE_PATH;

typedef struct {
  BOOLEAN                    Used;
  EFI_KEY_DATA               Key;
  EFI_KEY_NOTIFY_FUNCTION    Function;
} TOUCH_NOTIFY;

STATIC TOUCH_DEVICE_PATH  mDevicePath = {
  {
    { HARDWARE_DEVICE_PATH,                                                                                                                                             HW_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 }
    },
    TOUCH_KEYS_DEVICE_GUID
  },
  { END_DEVICE_PATH_TYPE,                                                                                                                                               END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 }
  }
};

//
// The on-screen keyboard's protocol, as ExtrasPkg declares it
// (Include/Protocol/RockchipOnScreenKeyboard.h, whose GUID and layout are
// kept stable for its users).  Mirrored here so that this driver builds
// without ExtrasPkg; it only finds the keyboard in an image that has one.
//
#define TOUCH_OSK_PROTOCOL_GUID \
  { 0x9f66333f, 0xfa49, 0x4162, { 0x83, 0xa3, 0x69, 0x48, 0x04, 0x1e, 0xad, 0x83 } }

typedef struct _TOUCH_OSK_PROTOCOL TOUCH_OSK_PROTOCOL;

typedef
EFI_STATUS
(EFIAPI *TOUCH_OSK_ADD_TOUCH_SCREEN)(
  IN TOUCH_OSK_PROTOCOL             *This,
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *Pointer
  );

typedef
BOOLEAN
(EFIAPI *TOUCH_OSK_TOUCH)(
  IN TOUCH_OSK_PROTOCOL  *This,
  IN BOOLEAN             Down,
  IN UINT64              X,
  IN UINT64              Y,
  IN UINT64              MaxX,
  IN UINT64              MaxY,
  IN UINTN               Fingers
  );

struct _TOUCH_OSK_PROTOCOL {
  TOUCH_OSK_ADD_TOUCH_SCREEN    AddTouchScreen;
  TOUCH_OSK_TOUCH               Touch;
};

STATIC EFI_GUID  mOskProtocolGuid = TOUCH_OSK_PROTOCOL_GUID;

STATIC EFI_I2C_MASTER_PROTOCOL  *mMaster;
STATIC UINT8                    mBus;
STATIC UINT8                    mAddress;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL  *mGop;
STATIC ROCKCHIP_DSI_PANEL_PROTOCOL   *mPanel;
STATIC VOID                     *mGopRegistration;
STATIC EFI_HANDLE               mHandle;
STATIC EFI_EVENT                mPollEvent;
STATIC EFI_EVENT                mWaitEvent;
STATIC UINT16                   mRotation;          // what the picture is turned by when it is turned
STATIC UINT16                   mTouchRotation;     // what it is turned by during the current touch
STATIC BOOLEAN                  mStopped;           // ExitBootServices

STATIC TOUCH_OSK_PROTOCOL                    *mOsk;
STATIC BOOLEAN                               mOskOwned;  // the current touch is the keyboard's

STATIC EFI_INPUT_KEY  mQueue[KEY_QUEUE_SIZE];
STATIC UINTN          mQueueHead;
STATIC UINTN          mQueueCount;
STATIC TOUCH_NOTIFY   mNotify[MAX_NOTIFY];

// gesture state
STATIC BOOLEAN  mDown;
STATIC BOOLEAN  mMoved;
STATIC BOOLEAN  mTwoFingers;
STATIC INT32    mStartX, mStartY;
STATIC INT32    mAnchorX, mAnchorY;
STATIC UINTN    mDownPolls;
STATIC INT32    mLastX, mLastY;           // last raw report, for the log
STATIC INT32    mLastNX, mLastNY;         // the same in the panel's native coordinates

//
// From the controller's configuration (read only, never written): the
// output range it reports in, and whether that range lies across the
// panel (a landscape range on a portrait panel or the other way round).
//
STATIC UINT32   mCfgMaxX;
STATIC UINT32   mCfgMaxY;
STATIC BOOLEAN  mInvertX;                 // raw X, within the configured range
STATIC BOOLEAN  mInvertY;                 // raw Y, within the configured range
STATIC BOOLEAN  mSwapXY;                  // after inverting

//
// The same touches as an absolute pointer, for TouchTest and for whatever
// wants a pointer later.  The coordinates are those of the picture: when
// the GOP is rotated the point is rotated with it and the two maxima are
// swapped, so that a pointer always lines up with what Blt draws.
// CurrentZ carries the number of fingers down.
//
STATIC EFI_ABSOLUTE_POINTER_MODE   mAbsMode = { 0, 0, 0, 799, 1279, 10, 0 };
STATIC UINT32                      mNativeMaxX = 799;
STATIC UINT32                      mNativeMaxY = 1279;
STATIC EFI_ABSOLUTE_POINTER_STATE  mAbsState;
STATIC BOOLEAN                     mAbsChanged;
STATIC EFI_EVENT                   mAbsEvent;

STATIC
UINT16
TouchCurrentRotation (
  VOID
  );

STATIC
EFI_STATUS
TouchTransfer (
  IN     UINT16   Register,
  IN OUT UINT8    *Buffer,
  IN     UINT32   Length,
  IN     BOOLEAN  Write
  )
{
  EFI_STATUS        Status;
  TOUCH_I2C_PACKET  Packet;
  UINT8             Out[4];

  if (mMaster == NULL) {
    return EFI_NOT_READY;
  }

  Out[0] = (UINT8)(Register >> 8);
  Out[1] = (UINT8)Register;

  if (Write) {
    if (Length > sizeof (Out) - 2) {
      return EFI_INVALID_PARAMETER;
    }

    CopyMem (&Out[2], Buffer, Length);
    Packet.OperationCount             = 1;
    Packet.Operation[0].Flags         = 0;
    Packet.Operation[0].LengthInBytes = 2 + Length;
    Packet.Operation[0].Buffer        = Out;
  } else {
    Packet.OperationCount             = 2;
    Packet.Operation[0].Flags         = 0;
    Packet.Operation[0].LengthInBytes = 2;
    Packet.Operation[0].Buffer        = Out;
    Packet.Operation[1].Flags         = I2C_FLAG_READ;
    Packet.Operation[1].LengthInBytes = Length;
    Packet.Operation[1].Buffer        = Buffer;
  }

  Status = mMaster->StartRequest (mMaster, mAddress, (EFI_I2C_REQUEST_PACKET *)&Packet, NULL, NULL);
  if (!EFI_ERROR (Status) && !Write && (Packet.Operation[1].LengthInBytes != Length)) {
    Status = EFI_DEVICE_ERROR;
  }

  return Status;
}

STATIC
VOID
TouchQueueKey (
  IN UINT16  ScanCode,
  IN CHAR16  UnicodeChar
  )
{
  EFI_KEY_DATA  KeyData;
  UINTN         Index;

  if (mQueueCount < KEY_QUEUE_SIZE) {
    Index                        = (mQueueHead + mQueueCount) % KEY_QUEUE_SIZE;
    mQueue[Index].ScanCode       = ScanCode;
    mQueue[Index].UnicodeChar    = UnicodeChar;
    mQueueCount++;
  }

  //
  // Hot keys (Esc during the boot countdown and the like) are not read from
  // the queue; whoever wants one registers for it.
  //
  ZeroMem (&KeyData, sizeof (KeyData));
  KeyData.Key.ScanCode    = ScanCode;
  KeyData.Key.UnicodeChar = UnicodeChar;

  for (Index = 0; Index < MAX_NOTIFY; Index++) {
    if (mNotify[Index].Used &&
        (mNotify[Index].Key.Key.ScanCode == ScanCode) &&
        (mNotify[Index].Key.Key.UnicodeChar == UnicodeChar) &&
        ((mNotify[Index].Key.KeyState.KeyShiftState & ~EFI_SHIFT_STATE_VALID) == 0))
    {
      mNotify[Index].Function (&KeyData);
    }
  }

  gBS->SignalEvent (mWaitEvent);
}

/**
  A raw report, in the controller's configured output range, as a point in
  the panel's native portrait coordinates (0 .. mNativeMaxX across a scan
  line, 0 .. mNativeMaxY down the lines).

  Done the way Linux's touchscreen properties are applied, so that the same
  three numbers can be handed to an OS driver (Dsdt.asl, TCH0 _DSD): invert
  raw X and/or Y within the configured range, then exchange X and Y, then
  scale each axis to the panel's.

  Which of them a controller needs depends on its configuration, which
  TouchReadConfig reads:

    800 x 1280, X2Y 0   LCKFB config 0x5F (TaishanPi 3M): as is.
    1280 x 800, X2Y 1   LCKFB config 0x60 (the TaishanPi 4M's 10.1 inch
                        screen): raw is landscape and turned 180 degrees
                        against the picture at 270, i.e. measured on the
                        board, picture = (1279 - rawX, 799 - rawY), which
                        in the native frame is (799 - rawY, rawX): invert
                        Y, exchange.
**/
STATIC
VOID
TouchRawToNative (
  IN  INT32  RawX,
  IN  INT32  RawY,
  OUT INT32  *X,
  OUT INT32  *Y
  )
{
  INT32   Ax;
  INT32   Ay;
  UINT32  RangeX;
  UINT32  RangeY;

  Ax     = MAX (RawX, 0);
  Ay     = MAX (RawY, 0);
  RangeX = (mCfgMaxX != 0) ? mCfgMaxX : (mNativeMaxX + 1);
  RangeY = (mCfgMaxY != 0) ? mCfgMaxY : (mNativeMaxY + 1);

  Ax = MIN (Ax, (INT32)RangeX - 1);
  Ay = MIN (Ay, (INT32)RangeY - 1);

  if (mInvertX) {
    Ax = (INT32)RangeX - 1 - Ax;
  }

  if (mInvertY) {
    Ay = (INT32)RangeY - 1 - Ay;
  }

  if (mSwapXY) {
    INT32   T;
    UINT32  R;

    T      = Ax;
    Ax     = Ay;
    Ay     = T;
    R      = RangeX;
    RangeX = RangeY;
    RangeY = R;
  }

  Ax = (INT32)(((UINT64)Ax * (mNativeMaxX + 1)) / RangeX);
  Ay = (INT32)(((UINT64)Ay * (mNativeMaxY + 1)) / RangeY);

  *X = MIN (Ax, (INT32)mNativeMaxX);
  *Y = MIN (Ay, (INT32)mNativeMaxY);
}

/**
  Read the controller's configuration and identity and log them.  Read only:
  the configuration area is the factory's and is never written (on the 3M a
  write replaced the factory configuration in the chip's flash).
**/
STATIC
VOID
TouchReadConfig (
  VOID
  )
{
  UINT8  Cfg[7];
  UINT8  Id[6];
  UINT8  Version;
  UINT8  Points;
  UINT8  Switch1;

  ZeroMem (Cfg, sizeof (Cfg));
  ZeroMem (Id, sizeof (Id));
  if (EFI_ERROR (TouchTransfer (GT_REG_CONFIG, Cfg, sizeof (Cfg), FALSE)) ||
      EFI_ERROR (TouchTransfer (GT_REG_ID, Id, sizeof (Id), FALSE)))
  {
    DEBUG ((DEBUG_WARN, "TouchKeys: could not read the controller's configuration; native range assumed\n"));
    mCfgMaxX = 0;
    mCfgMaxY = 0;
    return;
  }

  Version  = Cfg[0];
  mCfgMaxX = Cfg[1] | (Cfg[2] << 8);
  mCfgMaxY = Cfg[3] | (Cfg[4] << 8);
  Points   = Cfg[5];
  Switch1  = Cfg[6];

  DEBUG ((
    DEBUG_INFO,
    "TouchKeys: GT \"%c%c%c%c\" fw 0x%04x, config 0x%02x: X max %u, Y max %u, %u points, module_switch1 0x%02x (X2Y %u, INT trigger %u)\n",
    Id[0], Id[1], Id[2] ? Id[2] : ' ', Id[3] ? Id[3] : ' ',
    Id[4] | (Id[5] << 8),
    Version,
    mCfgMaxX,
    mCfgMaxY,
    Points,
    Switch1,
    (Switch1 & GT_X2Y) ? 1 : 0,
    Switch1 & 0x03
    ));

  //
  // A range of 0 or larger than any panel this driver serves is not a
  // configuration to trust: report the panel's native range instead.
  //
  if ((mCfgMaxX == 0) || (mCfgMaxY == 0) || (mCfgMaxX > 4096) || (mCfgMaxY > 4096)) {
    DEBUG ((DEBUG_WARN, "TouchKeys: configured range %ux%u not usable; native range assumed\n", mCfgMaxX, mCfgMaxY));
    mCfgMaxX = 0;
    mCfgMaxY = 0;
    return;
  }

  //
  // A range that lies across the panel (landscape on this portrait panel)
  // is the LCKFB 0x60 configuration measured on the TaishanPi 4M: invert
  // raw Y, then exchange.  One that matches the panel is used as is (the
  // 3M's 0x5F).  Any other combination has not been seen; it is used as is
  // and the per-touch log shows what it needs.
  //
  if ((mCfgMaxX != mCfgMaxY) &&
      ((mCfgMaxX > mCfgMaxY) != (mNativeMaxX > mNativeMaxY)))
  {
    mInvertX = FALSE;
    mInvertY = TRUE;
    mSwapXY  = TRUE;
  } else {
    mInvertX = FALSE;
    mInvertY = FALSE;
    mSwapXY  = FALSE;
  }

  DEBUG ((
    DEBUG_INFO,
    "TouchKeys: raw %ux%u -> panel %ux%u: inverted-x %u, inverted-y %u, swapped-x-y %u\n",
    mCfgMaxX,
    mCfgMaxY,
    mNativeMaxX + 1,
    mNativeMaxY + 1,
    mInvertX,
    mInvertY,
    mSwapXY
    ));
}

/**
  A drag of (Dx, Dy) in the panel's native coordinates, as seen on the
  picture the firmware draws.  Same mapping as LcdGraphicsOutputDxe's rotated
  Blt: 270 puts the picture's top at the panel's left edge, 90 at its right,
  180 turns it upside down.
**/
STATIC
VOID
TouchToPicture (
  IN  INT32  Dx,
  IN  INT32  Dy,
  OUT INT32  *PictureDx,
  OUT INT32  *PictureDy
  )
{
  switch (mTouchRotation) {
    case 270:
      *PictureDx = -Dy;
      *PictureDy = Dx;
      break;
    case 90:
      *PictureDx = Dy;
      *PictureDy = -Dx;
      break;
    case 180:
      *PictureDx = -Dx;
      *PictureDy = -Dy;
      break;
    default:
      *PictureDx = Dx;
      *PictureDy = Dy;
      break;
  }
}

STATIC
VOID
EFIAPI
TouchPoll (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINT8  Status;
  UINT8  Point[5];
  UINT8  Zero = 0;
  UINTN  Fingers;
  INT32  X, Y, Dx, Dy;
  INT32  RawX, RawY;
  BOOLEAN  First;

  if (mStopped) {
    return;
  }

  //
  // Between touches, follow the picture: the rotation goes off and on with
  // the images that are started, and the pointer's range goes with it.
  //
  if (!mDown) {
    mTouchRotation = TouchCurrentRotation ();
    if ((mTouchRotation == 90) || (mTouchRotation == 270)) {
      mAbsMode.AbsoluteMaxX = mNativeMaxY;
      mAbsMode.AbsoluteMaxY = mNativeMaxX;
    } else {
      mAbsMode.AbsoluteMaxX = mNativeMaxX;
      mAbsMode.AbsoluteMaxY = mNativeMaxY;
    }
  }

  if (EFI_ERROR (TouchTransfer (GT_REG_STATUS, &Status, 1, FALSE))) {
    return;
  }

  if ((Status & 0x80) == 0) {
    // No new report.  A finger that stays down keeps reporting, so this is
    // only the gap between two reports.
    if (mDown) {
      mDownPolls++;
    }

    return;
  }

  Fingers = Status & 0x0F;

  if (Fingers > 0) {
    if (EFI_ERROR (TouchTransfer (GT_REG_POINT0, Point, sizeof (Point), FALSE))) {
      TouchTransfer (GT_REG_STATUS, &Zero, 1, TRUE);
      return;
    }

    RawX = Point[1] | (Point[2] << 8);
    RawY = Point[3] | (Point[4] << 8);
    TouchRawToNative (RawX, RawY, &X, &Y);

    //
    // The inverse of LcdRotatedPixel(): at 270 the picture's top edge is
    // the panel's left edge, at 90 it is the panel's right edge, at 180 the
    // picture is upside down.  A controller that reports past the panel's
    // edge is clamped to it.
    //
    switch (mTouchRotation) {
      case 270:
        mAbsState.CurrentX    = (UINT64)((INT32)mNativeMaxY - Y);
        mAbsState.CurrentY    = (UINT64)X;
        break;
      case 90:
        mAbsState.CurrentX    = (UINT64)Y;
        mAbsState.CurrentY    = (UINT64)((INT32)mNativeMaxX - X);
        break;
      case 180:
        mAbsState.CurrentX    = (UINT64)((INT32)mNativeMaxX - X);
        mAbsState.CurrentY    = (UINT64)((INT32)mNativeMaxY - Y);
        break;
      default:
        mAbsState.CurrentX    = (UINT64)X;
        mAbsState.CurrentY    = (UINT64)Y;
        break;
    }

    mAbsState.CurrentZ      = Fingers;
    mAbsState.ActiveButtons = EFI_ABSP_TouchActive;
    mAbsChanged             = TRUE;
    gBS->SignalEvent (mAbsEvent);

    First = !mDown;
    if (!mDown) {
      mDown       = TRUE;
      mMoved      = FALSE;
      mTwoFingers = FALSE;
      mStartX     = mAnchorX = X;
      mStartY     = mAnchorY = Y;
      mDownPolls  = 0;
      mOskOwned   = FALSE;
    }

    if (First) {
      DEBUG ((
        DEBUG_INFO,
        "TouchKeys: down raw %d,%d -> native %d,%d -> %Lu,%Lu (rotation %u, max %Lu,%Lu)\n",
        RawX,
        RawY,
        X,
        Y,
        mAbsState.CurrentX,
        mAbsState.CurrentY,
        mTouchRotation,
        mAbsMode.AbsoluteMaxX,
        mAbsMode.AbsoluteMaxY
        ));
    }

    mLastX  = RawX;
    mLastY  = RawY;
    mLastNX = X;
    mLastNY = Y;

    mDownPolls++;
    if (Fingers >= 2) {
      mTwoFingers = TRUE;
    }

    //
    // The keyboard decides on the first report of a touch whether it is
    // its own; it keeps that answer to the end of the touch.
    //
    if (mOsk != NULL) {
      if (mOsk->Touch (mOsk, TRUE, mAbsState.CurrentX, mAbsState.CurrentY, mAbsMode.AbsoluteMaxX, mAbsMode.AbsoluteMaxY, Fingers) && First) {
        mOskOwned = TRUE;
      }
    }

    if (mOskOwned) {
      TouchTransfer (GT_REG_STATUS, &Zero, 1, TRUE);
      return;
    }

    TouchToPicture (X - mAnchorX, Y - mAnchorY, &Dx, &Dy);

    if (!mTwoFingers) {
      if ((ABS (Dy) >= STEP_PIXELS) && (ABS (Dy) >= ABS (Dx))) {
        TouchQueueKey ((Dy > 0) ? SCAN_DOWN : SCAN_UP, 0);
        mMoved   = TRUE;
        mAnchorX = X;
        mAnchorY = Y;
      } else if ((ABS (Dx) >= STEP_PIXELS) && (ABS (Dx) > ABS (Dy))) {
        TouchQueueKey ((Dx > 0) ? SCAN_RIGHT : SCAN_LEFT, 0);
        mMoved   = TRUE;
        mAnchorX = X;
        mAnchorY = Y;
      }
    }
  } else if (mDown) {
    // released
    mDown = FALSE;

    DEBUG ((
      DEBUG_INFO,
      "TouchKeys: up raw %d,%d -> native %d,%d -> %Lu,%Lu (rotation %u), %a\n",
      mLastX,
      mLastY,
      mLastNX,
      mLastNY,
      mAbsState.CurrentX,
      mAbsState.CurrentY,
      mTouchRotation,
      mOskOwned ? "keyboard's" : (mTwoFingers ? "two fingers: Esc" :
                                  (mMoved ? "drag" : ((mDownPolls >= LONG_PRESS_POLLS) ? "long press: Esc" : "tap: Enter")))
      ));

    mAbsState.CurrentZ      = 0;
    mAbsState.ActiveButtons = 0;
    mAbsChanged             = TRUE;
    gBS->SignalEvent (mAbsEvent);

    if (mOsk != NULL) {
      mOsk->Touch (mOsk, FALSE, 0, 0, mAbsMode.AbsoluteMaxX, mAbsMode.AbsoluteMaxY, 0);
    }

    if (mOskOwned) {
      mOskOwned = FALSE;
    } else if (mTwoFingers) {
      TouchQueueKey (SCAN_ESC, 0);
    } else if (!mMoved) {
      if (mDownPolls >= LONG_PRESS_POLLS) {
        TouchQueueKey (SCAN_ESC, 0);
      } else {
        TouchQueueKey (SCAN_NULL, CHAR_CARRIAGE_RETURN);
      }
    }
  }

  TouchTransfer (GT_REG_STATUS, &Zero, 1, TRUE);
}

//
// Simple Text Input (and Ex)
//

STATIC
EFI_STATUS
EFIAPI
TouchReset (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  IN BOOLEAN                         ExtendedVerification
  )
{
  mQueueHead  = 0;
  mQueueCount = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TouchReadKeyStroke (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_TPL  Tpl;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  if (mQueueCount == 0) {
    gBS->RestoreTPL (Tpl);
    return EFI_NOT_READY;
  }

  *Key       = mQueue[mQueueHead];
  mQueueHead = (mQueueHead + 1) % KEY_QUEUE_SIZE;
  mQueueCount--;
  gBS->RestoreTPL (Tpl);

  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
TouchWaitForKey (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mQueueCount > 0) {
    gBS->SignalEvent (Event);
  }
}

STATIC
EFI_STATUS
EFIAPI
TouchResetEx (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN BOOLEAN                            ExtendedVerification
  )
{
  return TouchReset (NULL, ExtendedVerification);
}

STATIC
EFI_STATUS
EFIAPI
TouchReadKeyStrokeEx (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  OUT EFI_KEY_DATA                       *KeyData
  )
{
  if (KeyData == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (KeyData, sizeof (*KeyData));
  return TouchReadKeyStroke (NULL, &KeyData->Key);
}

STATIC
EFI_STATUS
EFIAPI
TouchSetState (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN EFI_KEY_TOGGLE_STATE               *KeyToggleState
  )
{
  return EFI_UNSUPPORTED;
}

STATIC
EFI_STATUS
EFIAPI
TouchRegisterKeyNotify (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN  EFI_KEY_DATA                       *KeyData,
  IN  EFI_KEY_NOTIFY_FUNCTION            KeyNotificationFunction,
  OUT VOID                               **NotifyHandle
  )
{
  UINTN  Index;

  if ((KeyData == NULL) || (KeyNotificationFunction == NULL) || (NotifyHandle == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  for (Index = 0; Index < MAX_NOTIFY; Index++) {
    if (!mNotify[Index].Used) {
      mNotify[Index].Used     = TRUE;
      mNotify[Index].Key      = *KeyData;
      mNotify[Index].Function = KeyNotificationFunction;
      *NotifyHandle           = &mNotify[Index];
      return EFI_SUCCESS;
    }
  }

  return EFI_OUT_OF_RESOURCES;
}

STATIC
EFI_STATUS
EFIAPI
TouchUnregisterKeyNotify (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN VOID                               *NotificationHandle
  )
{
  UINTN  Index;

  for (Index = 0; Index < MAX_NOTIFY; Index++) {
    if (NotificationHandle == &mNotify[Index]) {
      mNotify[Index].Used = FALSE;
      return EFI_SUCCESS;
    }
  }

  return EFI_INVALID_PARAMETER;
}

STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL  mTextIn = {
  TouchReset,
  TouchReadKeyStroke,
  NULL
};

STATIC EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  mTextInEx = {
  TouchResetEx,
  TouchReadKeyStrokeEx,
  NULL,
  TouchSetState,
  TouchRegisterKeyNotify,
  TouchUnregisterKeyNotify
};

//
// Absolute Pointer
//

STATIC
EFI_STATUS
EFIAPI
TouchAbsReset (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  IN BOOLEAN                        ExtendedVerification
  )
{
  mAbsChanged = FALSE;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TouchAbsGetState (
  IN  EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  OUT EFI_ABSOLUTE_POINTER_STATE     *State
  )
{
  EFI_TPL  Tpl;

  if (State == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  if (!mAbsChanged) {
    gBS->RestoreTPL (Tpl);
    return EFI_NOT_READY;
  }

  *State      = mAbsState;
  mAbsChanged = FALSE;
  gBS->RestoreTPL (Tpl);

  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
TouchAbsWait (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mAbsChanged) {
    gBS->SignalEvent (Event);
  }
}

STATIC EFI_ABSOLUTE_POINTER_PROTOCOL  mAbsPointer = {
  TouchAbsReset,
  TouchAbsGetState,
  NULL,
  &mAbsMode
};

/**
  Offer TouchTest in the boot manager.  It is an application in the same
  firmware volume as this driver; the option is only added on a board where
  the controller answered, and only once.
**/
STATIC
VOID
TouchAddTestOption (
  IN EFI_HANDLE  ImageHandle
  )
{
  EFI_STATUS                         Status;
  EFI_GUID                           FileGuid = TOUCH_TEST_FILE_GUID;
  EFI_LOADED_IMAGE_PROTOCOL          *LoadedImage;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  FileNode;
  EFI_DEVICE_PATH_PROTOCOL           *Path;
  EFI_BOOT_MANAGER_LOAD_OPTION       Option;
  EFI_BOOT_MANAGER_LOAD_OPTION       *Options;
  UINTN                              Count;

  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&LoadedImage);
  if (EFI_ERROR (Status)) {
    return;
  }

  Path = DevicePathFromHandle (LoadedImage->DeviceHandle);
  if (Path == NULL) {
    return;
  }

  EfiInitializeFwVolDevicepathNode (&FileNode, &FileGuid);
  Path = AppendDevicePathNode (Path, (EFI_DEVICE_PATH_PROTOCOL *)&FileNode);
  if (Path == NULL) {
    return;
  }

  Status = EfiBootManagerInitializeLoadOption (
             &Option,
             LoadOptionNumberUnassigned,
             LoadOptionTypeBoot,
             LOAD_OPTION_ACTIVE | LOAD_OPTION_CATEGORY_APP,
             L"Touch Test",
             Path,
             NULL,
             0
             );
  FreePool (Path);
  if (EFI_ERROR (Status)) {
    return;
  }

  Options = EfiBootManagerGetLoadOptions (&Count, LoadOptionTypeBoot);
  if (EfiBootManagerFindLoadOption (&Option, Options, Count) == -1) {
    Status = EfiBootManagerAddLoadOptionVariable (&Option, MAX_UINTN);
    DEBUG ((DEBUG_INFO, "TouchKeys: boot option \"Touch Test\" added: %r\n", Status));
  }

  EfiBootManagerFreeLoadOption (&Option);
  EfiBootManagerFreeLoadOptions (Options, Count);
}

/**
  How the picture on the panel is turned right now: the CurrentRotation
  LcdGraphicsOutputDxe keeps in the panel protocol every time it changes
  the GOP's geometry, the same state its rotated Blt draws with (it takes
  the rotation off while an OS loader or an application from a disk runs,
  and puts it back afterwards).  Asked between touches.

  (The first port looked at the PixelFormat of the GOP it was handed by
  the protocol notification, which can be the console splitter's rather
  than LcdGraphicsOutputDxe's, so touches stayed in native portrait while
  the menus were drawn at 270.)
**/
STATIC
UINT16
TouchCurrentRotation (
  VOID
  )
{
  if (mPanel == NULL) {
    return 0;
  }

  switch (mPanel->CurrentRotation) {
    case 90:
    case 180:
    case 270:
      return mPanel->CurrentRotation;
    default:
      return 0;
  }
}

/**
  The I2C master of bus Bus.  I2cDxe puts ROCKCHIP_I2C_MASTER_PROTOCOL, with
  the bus number in it, on the same handle as EFI_I2C_MASTER_PROTOCOL.  (Not
  the bus number in the handle's device path: after the 20-byte
  VENDOR_DEVICE_PATH, I2C_DEVICE_PATH's UINTN sits at offset 24, and the
  3M driver's read at offset 20 only matches bus 0.)
**/
STATIC
EFI_I2C_MASTER_PROTOCOL *
TouchFindMaster (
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
    return NULL;
  }

  Master = NULL;
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gRockchipI2cMasterProtocolGuid, (VOID **)&RkMaster);
    if (EFI_ERROR (Status) || (RkMaster->Bus != Bus)) {
      continue;
    }

    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiI2cMasterProtocolGuid, (VOID **)&Master))) {
      Master = NULL;
    }

    break;
  }

  gBS->FreePool (Handles);
  return Master;
}

//
// The DSDT's touch device for bus N (TaishanPi4M/AcpiTables/Dsdt.asl,
// \_SB.I2CN.TCH0) is hidden by "Name (TCNP, 0)" and addressed through
// "Name (TCNA, 0x5D)".  At ReadyToBoot (the DSDT is installed at EndOfDxe,
// and the order of two such callbacks is not fixed) the flag's ZeroOp is
// turned into a OneOp and, if the controller answered elsewhere, the
// address byte is replaced; then the checksum.  Nothing else in the table is
// touched, and a name that is not found as expected leaves it alone.
//
STATIC
BOOLEAN
TouchAcpiPatch (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *Dsdt,
  IN     CONST CHAR8                  *Name,
  IN     UINT8                        ExpectedOp,
  IN     UINT8                        ExpectedValue,
  IN     UINT8                        NewValue
  )
{
  UINT8  *Aml;
  UINTN  Index;
  UINTN  At;

  Aml = (UINT8 *)Dsdt;
  for (Index = sizeof (EFI_ACPI_DESCRIPTION_HEADER);
       Index + 3 + AML_NAME_SEG_SIZE < Dsdt->Length;
       Index++)
  {
    if ((Aml[Index] != AML_NAME_OP) ||
        (CompareMem (&Aml[Index + 1], Name, AML_NAME_SEG_SIZE) != 0))
    {
      continue;
    }

    At = Index + 1 + AML_NAME_SEG_SIZE;
    if (ExpectedOp == AML_BYTE_PREFIX) {
      //
      // "Name (TCNA, 0x5D)": BytePrefix and the value.
      //
      if ((Aml[At] != AML_BYTE_PREFIX) || (Aml[At + 1] != ExpectedValue)) {
        continue;
      }

      Aml[At + 1] = NewValue;
    } else {
      //
      // "Name (TCNP, 0)": a single ZeroOp, turned into a OneOp.
      //
      if (Aml[At] != ExpectedOp) {
        continue;
      }

      Aml[At] = NewValue;
    }

    return TRUE;
  }

  return FALSE;
}

STATIC
VOID
EFIAPI
TouchReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                   Status;
  EFI_ACPI_SDT_PROTOCOL        *AcpiSdt;
  EFI_ACPI_DESCRIPTION_HEADER  *Dsdt;
  UINTN                        TableIndex;
  UINTN                        TableKey;
  CHAR8                        Flag[AML_NAME_SEG_SIZE + 1];
  CHAR8                        Addr[AML_NAME_SEG_SIZE + 1];
  BOOLEAN                      Shown;
  BOOLEAN                      Moved;

  gBS->CloseEvent (Event);

  Status = gBS->LocateProtocol (&gEfiAcpiSdtProtocolGuid, NULL, (VOID **)&AcpiSdt);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "TouchKeys: no ACPI, nothing to tell the OS\n"));
    return;
  }

  TableIndex = 0;
  Status     = AcpiLocateTableBySignature (
                 AcpiSdt,
                 EFI_ACPI_6_3_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE,
                 &TableIndex,
                 &Dsdt,
                 &TableKey
                 );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "TouchKeys: no DSDT (%r)\n", Status));
    return;
  }

  AsciiSPrint (Flag, sizeof (Flag), "TC%uP", mBus % 10);
  AsciiSPrint (Addr, sizeof (Addr), "TC%uA", mBus % 10);

  Moved = TRUE;
  if (mAddress != 0x5D) {
    Moved = TouchAcpiPatch (Dsdt, Addr, AML_BYTE_PREFIX, 0x5D, mAddress);
  }

  Shown = Moved && TouchAcpiPatch (Dsdt, Flag, AML_ZERO_OP, 0, AML_ONE_OP);
  if (Shown || (mAddress != 0x5D)) {
    AcpiUpdateChecksum ((UINT8 *)Dsdt, Dsdt->Length);
  }

  DEBUG ((
    DEBUG_INFO,
    "TouchKeys: DSDT %a %a, touch screen at I2C%u 0x%02x %a the OS\n",
    Flag,
    Shown ? "= 1" : "not found",
    mBus,
    mAddress,
    Shown ? "shown to" : "NOT shown to"
    ));
}

/**
  The OS takes over: no more I2C traffic, no more keys.
**/
STATIC
VOID
EFIAPI
TouchExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  mStopped = TRUE;
  if (mPollEvent != NULL) {
    gBS->SetTimer (mPollEvent, TimerCancel, 0);
  }
}

/**
  The panel the GOP draws on, if it is a DSI panel whose touch controller
  was found.
**/
STATIC
ROCKCHIP_DSI_PANEL_PROTOCOL *
TouchFindPanel (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_HANDLE                   *Handles;
  UINTN                        Count;
  UINTN                        Index;
  ROCKCHIP_DSI_PANEL_PROTOCOL  *Panel;
  ROCKCHIP_DSI_PANEL_PROTOCOL  *Found;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gRockchipDsiPanelProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return NULL;
  }

  Found = NULL;
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gRockchipDsiPanelProtocolGuid, (VOID **)&Panel);
    if (!EFI_ERROR (Status) && Panel->GopPrimary && (Panel->TouchI2cAddress != 0)) {
      Found = Panel;
      break;
    }
  }

  gBS->FreePool (Handles);
  return Found;
}

/**
  Runs when LcdGraphicsOutputDxe installs the GOP: by then the panels have
  been detected and the primary one is marked.
**/
STATIC
VOID
EFIAPI
TouchGopInstalled (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                   Status;
  UINT8                        Id[4] = { 0, 0, 0, 0 };
  UINTN                        Frequency;
  UINT16                       Setting;
  ROCKCHIP_DSI_PANEL_PROTOCOL  *Panel;
  EFI_EVENT                    ExitEvent;
  EFI_EVENT                    ReadyToBootEvent;
  EFI_HANDLE                   GopHandle;
  UINTN                        Size;

  Size   = sizeof (GopHandle);
  Status = gBS->LocateHandle (ByRegisterNotify, NULL, mGopRegistration, &Size, &GopHandle);
  if (EFI_ERROR (Status)) {
    return;
  }

  gBS->CloseEvent (Event);

  Status = gBS->HandleProtocol (GopHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&mGop);
  if (EFI_ERROR (Status)) {
    mGop = NULL;
  }

  Panel = TouchFindPanel ();
  if (Panel == NULL) {
    DEBUG ((DEBUG_INFO, "TouchKeys: the display is not a DSI screen with a touch controller\n"));
    return;
  }

  mPanel   = Panel;
  mBus     = Panel->TouchI2cBus;
  mAddress = Panel->TouchI2cAddress;

  mMaster = TouchFindMaster (mBus);
  if (mMaster == NULL) {
    DEBUG ((DEBUG_INFO, "TouchKeys: no I2C%u master\n", mBus));
    return;
  }

  Frequency = 100000;
  mMaster->SetBusFrequency (mMaster, &Frequency);

  Status = TouchTransfer (GT_REG_ID, Id, sizeof (Id), FALSE);
  if (EFI_ERROR (Status) || (Id[0] < '0') || (Id[0] > '9') || (Id[1] < '0') || (Id[1] > '9')) {
    DEBUG ((DEBUG_INFO, "TouchKeys: no Goodix controller at I2C%u 0x%02x (%r)\n", mBus, mAddress, Status));
    mMaster = NULL;
    return;
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  TouchReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &ReadyToBootEvent
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "TouchKeys: no ReadyToBoot event, the OS will not see the touch screen: %r\n", Status));
  }

  //
  // The rotation of the picture, worked out as LcdGraphicsOutputDxe does:
  // 90, 180 or 270 if the setting names one, the panel's own for Default
  // (0), none for None (1).
  //
  Setting = PcdGet16 (PcdDisplayRotation);
  if ((Setting == 90) || (Setting == 180) || (Setting == 270)) {
    mRotation = Setting;
  } else if ((Setting == 0) &&
             ((Panel->Rotation == 90) || (Panel->Rotation == 180) || (Panel->Rotation == 270)))
  {
    mRotation = Panel->Rotation;
  } else {
    mRotation = 0;
  }

  if ((Panel->NativeMode.HActive != 0) && (Panel->NativeMode.VActive != 0)) {
    mNativeMaxX           = Panel->NativeMode.HActive - 1;
    mNativeMaxY           = Panel->NativeMode.VActive - 1;
    mAbsMode.AbsoluteMaxX = mNativeMaxX;
    mAbsMode.AbsoluteMaxY = mNativeMaxY;
  }

  TouchReadConfig ();

  Status = gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, TouchWaitForKey, NULL, &mWaitEvent);
  if (EFI_ERROR (Status)) {
    return;
  }

  mTextIn.WaitForKey     = mWaitEvent;
  mTextInEx.WaitForKeyEx = mWaitEvent;

  Status = gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, TouchAbsWait, NULL, &mAbsEvent);
  if (EFI_ERROR (Status)) {
    return;
  }

  mAbsPointer.WaitForInput = mAbsEvent;

  //
  // Tell the on-screen keyboard about this screen before the pointer is
  // installed, so that it never reads the pointer itself.
  //
  if (EFI_ERROR (gBS->LocateProtocol (&mOskProtocolGuid, NULL, (VOID **)&mOsk)) ||
      EFI_ERROR (mOsk->AddTouchScreen (mOsk, (EFI_ABSOLUTE_POINTER_PROTOCOL *)&mAbsPointer)))
  {
    mOsk = NULL;
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &mHandle,
                  &gEfiDevicePathProtocolGuid,
                  &mDevicePath,
                  &gEfiSimpleTextInProtocolGuid,
                  &mTextIn,
                  &gEfiSimpleTextInputExProtocolGuid,
                  &mTextInEx,
                  &gEfiAbsolutePointerProtocolGuid,
                  &mAbsPointer,
                  &gEfiConsoleInDeviceGuid,
                  NULL,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "TouchKeys: could not install the input protocols: %r\n", Status));
    return;
  }

  // Let the console splitter take it now; BDS connects it again later.
  gBS->ConnectController (mHandle, NULL, NULL, TRUE);

  TouchAddTestOption ((EFI_HANDLE)Context);

  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, TouchPoll, NULL, &mPollEvent);
  if (!EFI_ERROR (Status)) {
    Status = gBS->SetTimer (mPollEvent, TimerPeriodic, POLL_100NS);
  }

  if (!EFI_ERROR (Status)) {
    gBS->CreateEventEx (
           EVT_NOTIFY_SIGNAL,
           TPL_NOTIFY,
           TouchExitBootServices,
           NULL,
           &gEfiEventExitBootServicesGuid,
           &ExitEvent
           );
  }

  DEBUG ((
    DEBUG_INFO,
    "TouchKeys: Goodix \"%c%c%c%c\" on I2C%u 0x%02x (DSI%u), picture rotation %u, polling %r, on-screen keyboard %a\n",
    Id[0], Id[1], Id[2] ? Id[2] : ' ', Id[3] ? Id[3] : ' ',
    mBus,
    mAddress,
    Panel->DsiId,
    mRotation,
    Status,
    (mOsk != NULL) ? "yes" : "no"
    ));
}

EFI_STATUS
EFIAPI
TouchKeysEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  //
  // Wait for the GOP: LcdGraphicsOutputDxe installs it at EndOfDxe, once
  // the panels have been detected and the primary one is marked.
  //
  if (EfiCreateProtocolNotifyEvent (
        &gEfiGraphicsOutputProtocolGuid,
        TPL_CALLBACK,
        TouchGopInstalled,
        ImageHandle,
        &mGopRegistration
        ) == NULL)
  {
    return EFI_OUT_OF_RESOURCES;
  }

  return EFI_SUCCESS;
}
