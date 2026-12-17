/** @file

  Copyright (c) 2025, Mario Bălănică <mariobalanica02@gmail.com>

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>

#include "LcdGraphicsOutputDxe.h"

STATIC
EFI_STATUS
LcdGraphicsBltCheckParameters (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *BltBuffer  OPTIONAL,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              SourceX,
  IN UINTN                              SourceY,
  IN UINTN                              DestinationX,
  IN UINTN                              DestinationY,
  IN UINTN                              Width,
  IN UINTN                              Height,
  IN UINTN                              Delta       OPTIONAL
  )
{
  UINT32  HorizontalResolution = This->Mode->Info->HorizontalResolution;
  UINT32  VerticalResolution   = This->Mode->Info->VerticalResolution;

  if ((Width == 0) || (Height == 0)) {
    return EFI_INVALID_PARAMETER;
  }

  if ((BltBuffer == NULL) &&
      ((BltOperation == EfiBltVideoFill) ||
       (BltOperation == EfiBltBufferToVideo) ||
       (BltOperation == EfiBltVideoToBltBuffer)))
  {
    ASSERT (FALSE);
    return EFI_INVALID_PARAMETER;
  }

  //
  // If we are reading data out of the video buffer,
  // check that the source area is within the display limits.
  //
  if ((BltOperation == EfiBltVideoToBltBuffer) ||
      (BltOperation == EfiBltVideoToVideo))
  {
    if ((SourceY + Height > VerticalResolution) ||
        (SourceX + Width > HorizontalResolution))
    {
      return EFI_INVALID_PARAMETER;
    }
  }

  //
  // If we are writing data into the video buffer,
  // check that the destination area is within the display limits.
  //
  if ((BltOperation == EfiBltVideoFill) ||
      (BltOperation == EfiBltBufferToVideo) ||
      (BltOperation == EfiBltVideoToVideo))
  {
    if ((DestinationY + Height > VerticalResolution) ||
        (DestinationX + Width > HorizontalResolution))
    {
      return EFI_INVALID_PARAMETER;
    }
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
LcdGraphicsBltWork (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *BltBuffer  OPTIONAL,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              SourceX,
  IN UINTN                              SourceY,
  IN UINTN                              DestinationX,
  IN UINTN                              DestinationY,
  IN UINTN                              Width,
  IN UINTN                              Height,
  IN UINTN                              Delta       OPTIONAL
  )
{
  EFI_STATUS  Status;
  UINT32      *FrameBuffer;
  UINT32      HorizontalResolution;
  UINTN       WidthInBytes;
  UINT32      *SourceBuffer;
  UINT32      *DestinationBuffer;
  UINTN       Y;

  FrameBuffer          = (UINT32 *)This->Mode->FrameBufferBase;
  HorizontalResolution = This->Mode->Info->HorizontalResolution;
  WidthInBytes         = Width * RK_BYTES_PER_PIXEL;

  Status = LcdGraphicsBltCheckParameters (
             This,
             BltBuffer,
             BltOperation,
             SourceX,
             SourceY,
             DestinationX,
             DestinationY,
             Width,
             Height,
             Delta
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  switch (BltOperation) {
    case EfiBltVideoFill:
      SourceBuffer = (UINT32 *)BltBuffer;

      for (Y = 0; Y < Height; Y++) {
        DestinationBuffer = FrameBuffer +
                            (DestinationY + Y) * HorizontalResolution +
                            DestinationX;

        SetMem32 (DestinationBuffer, WidthInBytes, *SourceBuffer);
      }

      break;

    case EfiBltVideoToBltBuffer:
      if (Delta == 0) {
        Delta = WidthInBytes;
      }

      for (Y = 0; Y < Height; Y++) {
        SourceBuffer = FrameBuffer +
                       (SourceY + Y) * HorizontalResolution +
                       SourceX;

        DestinationBuffer = (UINT32 *)((UINTN)BltBuffer +
                                       (DestinationY + Y) * Delta +
                                       DestinationX * RK_BYTES_PER_PIXEL);

        CopyMem (DestinationBuffer, SourceBuffer, WidthInBytes);
      }

      break;

    case EfiBltBufferToVideo:
      if (Delta == 0) {
        Delta = WidthInBytes;
      }

      for (Y = 0; Y < Height; Y++) {
        SourceBuffer = (UINT32 *)((UINTN)BltBuffer +
                                  (SourceY + Y) * Delta +
                                  SourceX * RK_BYTES_PER_PIXEL);

        DestinationBuffer = FrameBuffer +
                            (DestinationY + Y) * HorizontalResolution +
                            DestinationX;

        CopyMem (DestinationBuffer, SourceBuffer, WidthInBytes);
      }

      break;

    case EfiBltVideoToVideo:
      if (SourceY < DestinationY) {
        for (Y = Height; Y-- > 0;) {
          SourceBuffer = FrameBuffer +
                         (SourceY + Y) * HorizontalResolution +
                         SourceX;

          DestinationBuffer = FrameBuffer +
                              (DestinationY + Y) * HorizontalResolution +
                              DestinationX;

          CopyMem (DestinationBuffer, SourceBuffer, WidthInBytes);
        }
      } else {
        for (Y = 0; Y < Height; Y++) {
          SourceBuffer = FrameBuffer +
                         (SourceY + Y) * HorizontalResolution +
                         SourceX;

          DestinationBuffer = FrameBuffer +
                              (DestinationY + Y) * HorizontalResolution +
                              DestinationX;

          CopyMem (DestinationBuffer, SourceBuffer, WidthInBytes);
        }
      }

      break;

    default:
      return EFI_INVALID_PARAMETER;
  }

  return EFI_SUCCESS;
}

/**
  Where the pixel that is (X, Y) in the rotated picture lies in the
  framebuffer, which keeps the panel's native scan, NativeWidth pixels a
  line.  An affine map, worked out once per Blt call:

    Address = FrameBuffer + Origin + X * StepX + Y * StepY

  90:  the picture's top edge is the panel's right edge,
  180: the picture is upside down,
  270: the picture's top edge is the panel's left edge
  (clockwise rotation of the picture on the panel).
**/
typedef struct {
  UINT32    *FrameBuffer;
  INTN      Origin;
  INTN      StepX;
  INTN      StepY;
} LCD_ROTATION;

STATIC
VOID
LcdRotationInit (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL  *This,
  OUT LCD_ROTATION                  *Rot
  )
{
  INTN  NativeWidth;
  INTN  NativeHeight;

  Rot->FrameBuffer = (UINT32 *)(UINTN)This->Mode->FrameBufferBase;

  switch (LcdGraphicsEffectiveRotation ()) {
    case 180:
      NativeWidth  = This->Mode->Info->HorizontalResolution;
      NativeHeight = This->Mode->Info->VerticalResolution;
      Rot->Origin  = (NativeHeight - 1) * NativeWidth + NativeWidth - 1;
      Rot->StepX   = -1;
      Rot->StepY   = -NativeWidth;
      break;

    case 270:
      NativeWidth  = This->Mode->Info->VerticalResolution;
      NativeHeight = This->Mode->Info->HorizontalResolution;
      Rot->Origin  = (NativeHeight - 1) * NativeWidth;
      Rot->StepX   = -NativeWidth;
      Rot->StepY   = 1;
      break;

    case 90:
    default:
      NativeWidth = This->Mode->Info->VerticalResolution;
      Rot->Origin = NativeWidth - 1;
      Rot->StepX  = NativeWidth;
      Rot->StepY  = -1;
      break;
  }
}

#define LcdRotatedPixel(Rot, X, Y) \
  ((Rot).FrameBuffer + (Rot).Origin + (INTN)(X) * (Rot).StepX + (INTN)(Y) * (Rot).StepY)

STATIC
EFI_STATUS
LcdGraphicsBltRotatedWork (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *BltBuffer  OPTIONAL,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              SourceX,
  IN UINTN                              SourceY,
  IN UINTN                              DestinationX,
  IN UINTN                              DestinationY,
  IN UINTN                              Width,
  IN UINTN                              Height,
  IN UINTN                              Delta       OPTIONAL
  )
{
  EFI_STATUS    Status;
  LCD_ROTATION  Rot;
  UINTN         WidthInBytes;
  UINT32        *SourceBuffer;
  UINT32        *DestinationBuffer;
  UINTN         Y;
  UINTN         X;

  WidthInBytes = Width * RK_BYTES_PER_PIXEL;
  LcdRotationInit (This, &Rot);

  Status = LcdGraphicsBltCheckParameters (
             This,
             BltBuffer,
             BltOperation,
             SourceX,
             SourceY,
             DestinationX,
             DestinationY,
             Width,
             Height,
             Delta
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  switch (BltOperation) {
    case EfiBltVideoFill:
      SourceBuffer = (UINT32 *)BltBuffer;

      for (Y = 0; Y < Height; Y++) {
        for (X = 0; X < Width; X++) {
          DestinationBuffer  = LcdRotatedPixel (Rot, DestinationX + X, DestinationY + Y);
          *DestinationBuffer = *SourceBuffer;
        }
      }

      break;

    case EfiBltVideoToBltBuffer:
      if (Delta == 0) {
        Delta = WidthInBytes;
      }

      for (Y = 0; Y < Height; Y++) {
        for (X = 0; X < Width; X++) {
          SourceBuffer      = LcdRotatedPixel (Rot, SourceX + X, SourceY + Y);
          DestinationBuffer = (UINT32 *)((UINTN)BltBuffer +
                                         (DestinationY + Y) * Delta +
                                         (DestinationX + X) * RK_BYTES_PER_PIXEL);

          *DestinationBuffer = *SourceBuffer;
        }
      }

      break;

    case EfiBltBufferToVideo:
      if (Delta == 0) {
        Delta = WidthInBytes;
      }

      for (Y = 0; Y < Height; Y++) {
        for (X = 0; X < Width; X++) {
          SourceBuffer = (UINT32 *)((UINTN)BltBuffer +
                                    (SourceY + Y) * Delta +
                                    (SourceX + X) * RK_BYTES_PER_PIXEL);
          DestinationBuffer = LcdRotatedPixel (Rot, DestinationX + X, DestinationY + Y);

          *DestinationBuffer = *SourceBuffer;
        }
      }

      break;

    case EfiBltVideoToVideo:
      //
      // In the picture's coordinates, as an unrotated copy would: rows from
      // the bottom when moving down, columns from the right when moving
      // right on the same rows, so overlapping areas copy correctly.
      //
      if (SourceY < DestinationY) {
        for (Y = Height; Y-- > 0;) {
          for (X = 0; X < Width; X++) {
            *LcdRotatedPixel (Rot, DestinationX + X, DestinationY + Y) =
              *LcdRotatedPixel (Rot, SourceX + X, SourceY + Y);
          }
        }
      } else if ((SourceY == DestinationY) && (SourceX < DestinationX)) {
        for (Y = 0; Y < Height; Y++) {
          for (X = Width; X-- > 0;) {
            *LcdRotatedPixel (Rot, DestinationX + X, DestinationY + Y) =
              *LcdRotatedPixel (Rot, SourceX + X, SourceY + Y);
          }
        }
      } else {
        for (Y = 0; Y < Height; Y++) {
          for (X = 0; X < Width; X++) {
            *LcdRotatedPixel (Rot, DestinationX + X, DestinationY + Y) =
              *LcdRotatedPixel (Rot, SourceX + X, SourceY + Y);
          }
        }
      }

      break;

    default:
      return EFI_INVALID_PARAMETER;
  }

  return EFI_SUCCESS;
}

#if !defined (MDEPKG_NDEBUG)
//
// USBDBG: what drawing costs.  Every Blt that reaches the GOP is timed (with
// the on-screen keyboard's Blt hook in place, these are its draws from its
// shadow); at the first Blt 5 s or more after the last line, one line:
//
//   USBDBG gop <t> ms: <n> Blt in <window> ms, <busy> ms busy, max <us> us
//     (op <op> <w>x<h>), <n> full-screen
//
// op: 0 VideoFill, 1 VideoToBltBuffer, 2 BufferToVideo, 3 VideoToVideo.
//
STATIC UINT64  mBltWindowStartNs;
STATIC UINT64  mBltBusyNs;
STATIC UINT64  mBltMaxNs;
STATIC UINT32  mBltCount;
STATIC UINT32  mBltFull;
STATIC UINT32  mBltMaxOp;
STATIC UINTN   mBltMaxW;
STATIC UINTN   mBltMaxH;

STATIC
VOID
LcdGraphicsBltStats (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN UINT64                             StartNs,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              Width,
  IN UINTN                              Height
  )
{
  UINT64  Now;
  UINT64  Ns;

  Now = GetTimeInNanoSecond (GetPerformanceCounter ());
  Ns  = Now - StartNs;
  if (mBltWindowStartNs == 0) {
    mBltWindowStartNs = StartNs;
  }

  mBltCount++;
  mBltBusyNs += Ns;
  if (Ns > mBltMaxNs) {
    mBltMaxNs = Ns;
    mBltMaxOp = (UINT32)BltOperation;
    mBltMaxW  = Width;
    mBltMaxH  = Height;
  }

  if ((Width == This->Mode->Info->HorizontalResolution) && (Height == This->Mode->Info->VerticalResolution)) {
    mBltFull++;
  }

  if (Now - mBltWindowStartNs < 5000000000ULL) {
    return;
  }

  DEBUG ((
    DEBUG_WARN,
    "USBDBG gop %Lu ms: %u Blt in %Lu ms, %Lu ms busy, max %Lu us (op %u %ux%u), %u full-screen (%ux%u)\n",
    Now / 1000000,
    mBltCount,
    (Now - mBltWindowStartNs) / 1000000,
    mBltBusyNs / 1000000,
    mBltMaxNs / 1000,
    mBltMaxOp,
    (UINT32)mBltMaxW,
    (UINT32)mBltMaxH,
    mBltFull,
    This->Mode->Info->HorizontalResolution,
    This->Mode->Info->VerticalResolution
    ));
  mBltWindowStartNs = Now;
  mBltBusyNs        = 0;
  mBltMaxNs         = 0;
  mBltCount         = 0;
  mBltFull          = 0;
}

#endif

EFI_STATUS
EFIAPI
LcdGraphicsBlt (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *BltBuffer  OPTIONAL,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              SourceX,
  IN UINTN                              SourceY,
  IN UINTN                              DestinationX,
  IN UINTN                              DestinationY,
  IN UINTN                              Width,
  IN UINTN                              Height,
  IN UINTN                              Delta       OPTIONAL
  )
{
  EFI_STATUS  Status;

 #if !defined (MDEPKG_NDEBUG)
  UINT64  StartNs;

  StartNs = GetTimeInNanoSecond (GetPerformanceCounter ());
 #endif
  Status = LcdGraphicsBltWork (This, BltBuffer, BltOperation, SourceX, SourceY, DestinationX, DestinationY, Width, Height, Delta);
 #if !defined (MDEPKG_NDEBUG)
  LcdGraphicsBltStats (This, StartNs, BltOperation, Width, Height);
 #endif
  return Status;
}

EFI_STATUS
EFIAPI
LcdGraphicsBltRotated (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL  *BltBuffer  OPTIONAL,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              SourceX,
  IN UINTN                              SourceY,
  IN UINTN                              DestinationX,
  IN UINTN                              DestinationY,
  IN UINTN                              Width,
  IN UINTN                              Height,
  IN UINTN                              Delta       OPTIONAL
  )
{
  EFI_STATUS  Status;

 #if !defined (MDEPKG_NDEBUG)
  UINT64  StartNs;

  StartNs = GetTimeInNanoSecond (GetPerformanceCounter ());
 #endif
  Status = LcdGraphicsBltRotatedWork (This, BltBuffer, BltOperation, SourceX, SourceY, DestinationX, DestinationY, Width, Height, Delta);
 #if !defined (MDEPKG_NDEBUG)
  LcdGraphicsBltStats (This, StartNs, BltOperation, Width, Height);
 #endif
  return Status;
}
