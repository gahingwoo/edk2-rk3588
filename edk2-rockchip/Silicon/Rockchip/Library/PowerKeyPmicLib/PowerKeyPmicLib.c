/** @file
 *
 *  edk2-extras' PowerKeyDxe reaches the RK806 on SPI here.
 *
 *  UEFI runs on one core, so a transfer at the highest TPL is alone on the
 *  bus; one that was interrupted has its chip select on, and then nothing is
 *  done (RK806ReadIfIdle).  BL31 also uses this bus, but inside an SMC, which
 *  no timer interrupts.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/PowerKeyPmicLib.h>
#include <Library/RK806.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC BOOLEAN  mReady;

EFI_STATUS
EFIAPI
PowerKeyPmicInit (
  VOID
  )
{
  if (!mReady) {
    //
    // The pins and this module's copy of the settings; the voltages stay.
    //
    RK806Init ();
    mReady = TRUE;
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
PowerKeyPmicRead (
  IN  UINT8  Register,
  OUT UINT8  *Value
  )
{
  EFI_TPL     Tpl;
  EFI_STATUS  Status;

  Tpl    = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  Status = RK806ReadIfIdle (Register, Value);
  gBS->RestoreTPL (Tpl);
  return Status;
}
