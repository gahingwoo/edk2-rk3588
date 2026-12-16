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

STATIC
EFI_STATUS
LcdGraphicsBlt90Work (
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
  UINTN       X;

  FrameBuffer          = (UINT32 *)This->Mode->FrameBufferBase;
  HorizontalResolution = This->Mode->Info->VerticalResolution;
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
        for (X = 0; X < Width; X++) {
          DestinationBuffer = FrameBuffer +
                              (HorizontalResolution - 1 - (DestinationY + Y)) +
                              (DestinationX + X) * HorizontalResolution;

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
          SourceBuffer = FrameBuffer +
                         (HorizontalResolution - 1 - (SourceY + Y)) +
                         (SourceX + X) * HorizontalResolution;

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

          DestinationBuffer = FrameBuffer +
                              (HorizontalResolution - 1 - (DestinationY + Y)) +
                              (DestinationX + X) * HorizontalResolution;

          *DestinationBuffer = *SourceBuffer;
        }
      }

      break;

    case EfiBltVideoToVideo:
      if (SourceY < DestinationY) {
        for (Y = Height; Y-- > 0;) {
          for (X = 0; X < Width; X++) {
            SourceBuffer = FrameBuffer +
                           (HorizontalResolution - 1 - (SourceY + Y)) +
                           (SourceX + X) * HorizontalResolution;

            DestinationBuffer = FrameBuffer +
                                (HorizontalResolution - 1 - (DestinationY + Y)) +
                                (DestinationX + X) * HorizontalResolution;

            *DestinationBuffer = *SourceBuffer;
          }
        }
      } else {
        for (Y = 0; Y < Height; Y++) {
          for (X = 0; X < Width; X++) {
            SourceBuffer = FrameBuffer +
                           (HorizontalResolution - 1 - (SourceY + Y)) +
                           (SourceX + X) * HorizontalResolution;

            DestinationBuffer = FrameBuffer +
                                (HorizontalResolution - 1 - (DestinationY + Y)) +
                                (DestinationX + X) * HorizontalResolution;

            *DestinationBuffer = *SourceBuffer;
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
LcdGraphicsBlt90 (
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
  Status = LcdGraphicsBlt90Work (This, BltBuffer, BltOperation, SourceX, SourceY, DestinationX, DestinationY, Width, Height, Delta);
 #if !defined (MDEPKG_NDEBUG)
  LcdGraphicsBltStats (This, StartNs, BltOperation, Width, Height);
 #endif
  return Status;
}
