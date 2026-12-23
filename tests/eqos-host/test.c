/** @file
  DwcEqosSnpDxe's MAC address and transmit code (EqosUtil.c, compiled
  unchanged) over a made-up register file, on the host.

  The controller takes the address into its receive clock domain when the LOW
  word is written, together with the HIGH word it has at that moment. The
  driver once wrote low first: broadcasts came in, so DHCP half worked, and
  every unicast frame was dropped.

  The transmit DMA works up to, not including, the tail pointer. The driver
  once wrote the frame's own descriptor there: a frame left the board only
  when the next one was queued.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <stdio.h>
#include <string.h>
#include "Eqos.h"
#include <Library/DmaLib.h>

#define BASE  0x2a220000ULL

static UINT32  mReg[0x4000 / 4];
static UINT8   mFilter[6];      /* the address the receiver compares with */
static int     mFailed;

UINT32 EFIAPI MmioRead32 (IN UINTN Address) {
  return mReg[(Address - BASE) / 4];
}

UINT32 EFIAPI MmioWrite32 (IN UINTN Address, IN UINT32 Value) {
  UINTN  Offset = Address - BASE;

  mReg[Offset / 4] = Value;
  if (Offset == GMAC_MAC_ADDRESS0_LOW) {
    UINT32  High = mReg[GMAC_MAC_ADDRESS0_HIGH / 4];
    memcpy (mFilter, &Value, 4);
    memcpy (mFilter + 4, &High, 2);
  }
  return Value;
}

VOID EqosSetMacAddress (IN EFI_PHYSICAL_ADDRESS Base, IN EFI_MAC_ADDRESS *MacAddress);
VOID EqosGetMacAddress (IN EFI_PHYSICAL_ADDRESS Base, OUT EFI_MAC_ADDRESS *MacAddress);

EFI_STATUS EFIAPI DmaMap (IN DMA_MAP_OPERATION Operation, IN VOID *Host, IN OUT UINTN *Bytes, OUT PHYSICAL_ADDRESS *Device, OUT VOID **Mapping) {
  *Device  = 0x12345678;
  *Mapping = Host;
  return EFI_SUCCESS;
}

VOID EFIAPI MemoryFence (VOID) {
}

EFI_STATUS EqosDmaMapTxDescriptor (IN EQOS_PRIVATE_DATA *Eqos, IN UINT32 DescIndex, IN UINTN NumberOfBytes);

static void Check (int Ok, const char *What) {
  printf ("%s %s\n", Ok ? "ok  " : "FAIL", What);
  mFailed += !Ok;
}

int main (void) {
  static const UINT8  A[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
  static const UINT8  B[6] = { 0x02, 0x11, 0x22, 0x33, 0x99, 0xaa };
  EFI_MAC_ADDRESS     Mac;

  /* What a reset leaves. */
  mReg[GMAC_MAC_ADDRESS0_HIGH / 4] = 0x8000ffff;
  mReg[GMAC_MAC_ADDRESS0_LOW / 4]  = 0xffffffff;

  memset (&Mac, 0, sizeof (Mac));
  memcpy (Mac.Addr, A, 6);
  EqosSetMacAddress (BASE, &Mac);
  Check (!memcmp (mFilter, A, 6), "after a reset, the receiver has the whole address");
  Check ((mReg[GMAC_MAC_ADDRESS0_HIGH / 4] & GMAC_MAC_ADDRESS0_HIGH_AE) != 0, "the address is enabled");

  memcpy (Mac.Addr, B, 6);
  EqosSetMacAddress (BASE, &Mac);
  Check (!memcmp (mFilter, B, 6), "a new address with other last two bytes is taken whole");

  memset (&Mac, 0, sizeof (Mac));
  EqosGetMacAddress (BASE, &Mac);
  Check (!memcmp (Mac.Addr, B, 6), "reading it back gives the same bytes");

  {
    static EQOS_PRIVATE_DATA  Eqos;
    static UINT8              Ring[EQOS_TX_DESC_RING_SIZE] __attribute__ ((aligned (64)));
    static UINT8              Buffer[64];
    UINT32                    Index, Tail, Bad = 0;

    /* The DMA's address of the ring is not the CPU's. */
    Eqos.Base            = BASE;
    Eqos.TxDescs         = (VOID *)Ring;
    Eqos.TxDescsPhysAddr = 0x40000000;
    for (Index = 0; Index < EQOS_TX_DESC_COUNT; Index++) {
      Eqos.TxBuffers[Index] = Buffer;
      EqosDmaMapTxDescriptor (&Eqos, Index, sizeof (Buffer));
      Tail = (mReg[GMAC_DMA_CHAN0_TX_END_ADDR / 4] - 0x40000000) / EQOS_DESC_ALIGN;
      Bad += (Tail != (Index + 1) % EQOS_TX_DESC_COUNT);
    }
    Check (Bad == 0, "the transmit tail is the descriptor after each frame, and wraps");
  }
  return mFailed != 0;
}
