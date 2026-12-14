/** @file
 *
 *  The formset of the "About" page (AboutUiLib), a front page entry
 *  of its own.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK3588_ABOUT_FORMSET_GUID_H_
#define RK3588_ABOUT_FORMSET_GUID_H_

#define RK3588_ABOUT_FORMSET_GUID \
  { 0xe84a9164, 0x3dcf, 0x4c19, { 0x8a, 0x5c, 0x11, 0x04, 0xf1, 0x4c, 0x0e, 0x15 } }

#define RK3588_ABOUT_FORM_ID  0x0001

//
// The clock line, a read-only action whose callback refreshes it.
//
#define RK3588_ABOUT_KEY_CLOCK  0x1001

#endif // RK3588_ABOUT_FORMSET_GUID_H_
