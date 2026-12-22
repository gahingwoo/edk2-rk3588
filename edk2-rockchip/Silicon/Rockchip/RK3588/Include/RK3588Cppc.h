/** @file
 *
 *  RK3588 CPU DVFS for an ACPI OS: CPPC registers in a PCC subspace served
 *  by BL31 (arm-trusted-firmware-patches 0011, rk3588_cppc.c).  These
 *  values must match BL31's; AcpiPlatformDxe checks them against what
 *  RK_SIP_CPPC_ENABLE returns before it installs AcpiTables/Pcct.aslc and
 *  AcpiTables/Cppc.asl.
 *
 *  Copyright (c) 2026, Ga Hing Woo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef __RK3588_CPPC_H__
#define __RK3588_CPPC_H__

#define RK_SIP_CPPC_ENABLE  0x82000032
// x4 of RK_SIP_CPPC_ENABLE: hold the little cluster, whose clock and rail the
// L3 cache shares, up while a big cluster is fast (patch 0013).
#define RK_SIP_CPPC_L3_FOLLOWS_BIG  0x1

#define RK_SIP_CPPC_STATUS  0x82000033   // doorbell IRQs, probe, commands

// Shared memory of PCC subspace 0: page 14 of BL31's 1 MiB share.
#define RK3588_CPPC_PCC_BASE  0x0010E000
#define RK3588_CPPC_PCC_SIZE  0x100

// Doorbell: MAILBOX0 channel 1, B2A_DAT (raises SPI 62 to BL31).
#define RK3588_CPPC_DOORBELL  0xFEC6003C
// or B2A_CMD, when only that raises the interrupt (BL31 probes, returns it)
#define RK3588_CPPC_DOORBELL_CMD  0xFEC60038

// BL31's diagnostics page (rk3588_cppc.c), device memory; Cppc.asl reads it.
#define RK3588_CPPC_DIAG_BASE  0x0010D000

// Communication space (PCC GAS addresses are offsets into it), per domain.
#define RK3588_CPPC_DOM(d)        ((d) * 0x20)
#define RK3588_CPPC_DESIRED(d)    (RK3588_CPPC_DOM (d) + 0x00)
#define RK3588_CPPC_LIMITED(d)    (RK3588_CPPC_DOM (d) + 0x04)
#define RK3588_CPPC_REF_CTR(d)    (RK3588_CPPC_DOM (d) + 0x08)
#define RK3588_CPPC_DEL_CTR(d)    (RK3588_CPPC_DOM (d) + 0x10)

// Domains: 0 CPUL (CPU0-3), 1 CPUB01 (CPU4-5), 2 CPUB23 (CPU6-7).

#endif // __RK3588_CPPC_H__
