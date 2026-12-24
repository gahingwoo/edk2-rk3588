// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * Just enough of EDK2 to compile UsbDevicePort.c on a PC. Every call that
 * touches the board writes a word to the log in test.c.
 */
#ifndef SHIM_H_
#define SHIM_H_

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t   UINT8, BOOLEAN;
typedef uint16_t  UINT16, CHAR16;
typedef uint32_t  UINT32;
typedef uint64_t  UINT64;
typedef uintptr_t UINTN;
typedef char      CHAR8;
typedef void      VOID;
typedef UINTN     EFI_STATUS;
typedef void      *EFI_HANDLE;
typedef struct { UINT32 A; } EFI_GUID;

#define CONST const
#define STATIC static
#define IN
#define OUT
#define OPTIONAL
#define EFIAPI
#define TRUE  1
#define FALSE 0
#define ARRAY_SIZE(a) (sizeof (a) / sizeof ((a)[0]))
#define ERR(n) ((EFI_STATUS)((UINTN)1 << 63 | (n)))
#define EFI_SUCCESS        0
#define EFI_DEVICE_ERROR   ERR (7)
#define EFI_NOT_FOUND      ERR (14)
#define EFI_ACCESS_DENIED  ERR (15)
#define EFI_ERROR(s)       (((s) >> 63) != 0)
#define DEBUG(x)

typedef enum { Fusb302OrientationUnknown, Fusb302OrientationNormal, Fusb302OrientationReverse } FUSB302_ORIENTATION;
typedef struct { CONST CHAR8 *Name; } FUSB302_BUS;
typedef struct {
  FUSB302_BUS  Fusb302;
  VOID         (*Init)(VOID);
  VOID         (*VbusSet)(BOOLEAN On);
} USBC_PORT;

typedef struct { UINT64 AddrRangeMin; } EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR;
typedef struct _NON_DISCOVERABLE_DEVICE NON_DISCOVERABLE_DEVICE;
struct _NON_DISCOVERABLE_DEVICE {
  EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR  *Resources;
  EFI_STATUS                         (*Initialize)(NON_DISCOVERABLE_DEVICE *This);
};
typedef VOID EFI_PCI_IO_PROTOCOL;

enum { ByProtocol };
#define EFI_NATIVE_INTERFACE 0
#define EFI_OPEN_PROTOCOL_BY_DRIVER  0x10
#define EFI_OPEN_PROTOCOL_EXCLUSIVE  0x20
typedef struct {
  EFI_STATUS (*LocateHandleBuffer)(int, EFI_GUID *, VOID *, UINTN *, EFI_HANDLE **);
  EFI_STATUS (*HandleProtocol)(EFI_HANDLE, EFI_GUID *, VOID **);
  EFI_STATUS (*OpenProtocol)(EFI_HANDLE, EFI_GUID *, VOID **, EFI_HANDLE, EFI_HANDLE, UINT32);
  EFI_STATUS (*InstallMultipleProtocolInterfaces)(EFI_HANDLE *, ...);
} EFI_BOOT_SERVICES;

extern EFI_BOOT_SERVICES  *gBS;
extern EFI_HANDLE         gImageHandle;
extern EFI_GUID           gEdkiiNonDiscoverableDeviceProtocolGuid, gEfiPciIoProtocolGuid;
extern EFI_GUID           gRockchipResetTypeMaskromGuid;
extern UINT32             PcdUsbDiskBoardIdValue;
extern BOOLEAN            PcdUsbDiskModeValue;

#define FixedPcdGetBool(p)  p##Value
#define FixedPcdGet32(p)    p##Value
#define FreePool            free
#define MultU64x64(a, b)    ((UINT64)(a) * (UINT64)(b))
#define AsciiSPrint(b, n, f, v)  snprintf (b, n, "%016llX", (unsigned long long)(v))

CONST USBC_PORT *UsbcPortGet (UINT32 Id);
BOOLEAN Fusb302SinkEnter (CONST FUSB302_BUS *Bus);
BOOLEAN Fusb302SinkState (CONST FUSB302_BUS *Bus, BOOLEAN *Attached, FUSB302_ORIENTATION *Orientation);
VOID    OtpReadId (UINT8 Id[16]);
VOID    MicroSecondDelay (UINTN Us);
UINT32  MmioRead32 (UINTN Address);

#endif
