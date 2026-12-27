/** @file
 *
 *  The request record ArmbianOnce leaves on the eMMC for the SPL.
 *
 *  The SPL side is arch/arm/mach-rockchip/spl-armbian-once.c in U-Boot
 *  (CONFIG_SPL_ROCKCHIP_ARMBIAN_ONCE).  The two must agree on everything in
 *  this file.  Ported from edk2-rk3576, where the firmware FIT is at sector
 *  0x4000 and the request at 0x3FFF; the layout below is the RK3588 one.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef ARMBIAN_ONCE_H_
#define ARMBIAN_ONCE_H_

//
// eMMC user area, 512-byte sectors.  This firmware's image is written from
// sector 0: GPT, idblock at 64, FIT at 0x800 (image offset 0x100000), NV
// variables at image offset 0x7C0000, 8 MiB in all.  On the eMMC it sits
// in a GPT partition that starts at 0x800 ("uboot", 64 MiB).
//
//   0x40 ..  0x7FE  idblock (DDR init + SPL), about 300 KiB used
//   0x7FF           request record: outside every partition, zero in the
//                   firmware image, so flashing the image clears it
//   0x800           this firmware's FIT
//   0x4000          where Armbian (mainline U-Boot) puts its FIT on its own
//                   disk; also where u-boot-rockchip.bin's FIT lands
//   0x10000..0x17FFF  slot: a copy of Armbian's FIT, inside the firmware
//                   partition, past the 8 MiB image
//
#define ARMBIAN_ONCE_FIRMWARE_LBA  0x800    // this firmware's FIT (PcdFitImageFlashAddress / 512)
#define ARMBIAN_ONCE_FIT_LBA       0x4000   // Armbian's FIT on an Armbian disk
#define ARMBIAN_ONCE_REQUEST_LBA   0x7FF    // the sector just below the firmware FIT
#define ARMBIAN_ONCE_SLOT_LBA      0x10000  // 32 MiB: a copied U-Boot FIT
#define ARMBIAN_ONCE_SLOT_SECTORS  0x8000   // 16 MiB, to 48 MiB

//
// How much of the idblock at sector 64 is searched for the SPL tag: up to
// the firmware FIT, never into it (the FIT carries this firmware, whose
// binaries contain the tag too).
//
#define ARMBIAN_ONCE_IDB_BYTES  ((ARMBIAN_ONCE_FIRMWARE_LBA - 64) * 512)

#define ARMBIAN_ONCE_MAGIC    "ARMBONCE"
#define ARMBIAN_ONCE_VERSION  1

#define ARMBIAN_ONCE_TARGET_SD         1    // the FIT at sector 0x4000 of the SD card
#define ARMBIAN_ONCE_TARGET_EMMC_SLOT  2    // the copy at ARMBIAN_ONCE_SLOT_LBA
#define ARMBIAN_ONCE_TARGET_EMMC_FIT   3    // a U-Boot FIT at sector 0x4000 of the eMMC

//
// The SPL prints this string, so it is in every SPL that can do it.
//
#define ARMBIAN_ONCE_SPL_TAG  "ArmbianOnce/1"

//
// This one is in an SPL that gives U-Boot the command in the request.  An
// older one has U-Boot go through all drives, and ignores Command.
//
#define ARMBIAN_ONCE_SPL_COMMAND_TAG  "ArmbianCommand/1"

#pragma pack(1)
typedef struct {
  CHAR8     Magic[8];
  UINT32    Version;
  UINT32    Target;
  UINT32    SlotSector;     // ARMBIAN_ONCE_SLOT_LBA for TARGET_EMMC_SLOT, else 0
  UINT32    Reserved;
  CHAR8     Command[484];   // for U-Boot, NUL terminated; empty: the SPL's own
  UINT32    Crc32;          // CRC-32 (IEEE) of the 508 bytes before it
} ARMBIAN_ONCE_REQUEST;

//
// The optional data of an "Armbian (U-Boot)" boot option: the drive it is for
// (AP_DRIVE_*, ArmbianPlan.h).  Without it, whichever U-Boot finds first.
//
typedef struct {
  UINT32    Signature;
  UINT32    Drive;
} ARMBIAN_ONCE_OPTION;
#pragma pack()

#define ARMBIAN_ONCE_OPTION_SIGNATURE  SIGNATURE_32 ('A', 'R', 'M', 'D')

#endif // ARMBIAN_ONCE_H_
