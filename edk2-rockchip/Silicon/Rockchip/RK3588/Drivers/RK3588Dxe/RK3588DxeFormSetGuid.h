/** @file
 *
 *  Copyright (c) 2023, Mario Bălănică <mariobalanica02@gmail.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef __RK3588DXE_FORMSET_GUID_H__
#define __RK3588DXE_FORMSET_GUID_H__

#define RK3588DXE_FORMSET_GUID \
 { 0x10f41c33, 0xa468, 0x42cd, { 0x85, 0xee, 0x70, 0x43, 0x21, 0x3f, 0x73, 0xa3 } }

extern EFI_GUID  gRK3588DxeFormSetGuid;

//
// edk2-extras DebugReportDxe (DebugReportFormSet.h): its formset and form,
// linked from this page when the build has it (DEBUG_REPORT_ENABLE).
//
#define RK3588DXE_DEBUG_REPORT_FORMSET_GUID \
 { 0xbd543bec, 0xfaee, 0x487a, { 0x92, 0xce, 0xcd, 0xa6, 0xb9, 0x9d, 0x9d, 0xbe } }
#define RK3588DXE_DEBUG_REPORT_FORM_ID  1

#endif // __RK3588DXE_FORMSET_GUID_H__
