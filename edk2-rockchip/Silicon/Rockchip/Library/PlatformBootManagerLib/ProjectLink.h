/** @file
 *
 *  Where this firmware comes from, as the list of systems shows it beside the
 *  logo (OsPicker.c): in two lines of text, and as a QR code for a phone.
 *
 *  The code holds https://github.com/gahingwoo/edk2-rk3588
 *  (version 3, level M).  To make it again for another address:
 *
 *    qrencode -8 -l M -m 0 -t ASCIIi <address>
 *
 *  Two characters are a module, and a blank one is dark.  Here a row is a
 *  number, the leftmost module in its highest bit (PROJECT_QR_SIZE - 1).
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef PROJECT_LINK_H_
#define PROJECT_LINK_H_

#define PROJECT_LINK       L"github.com/gahingwoo/"
#define PROJECT_LINK_MORE  L"edk2-rk3588"
#define PROJECT_QR_SIZE    29

STATIC CONST UINT32  mProjectQr[PROJECT_QR_SIZE] = {
  0x1FCE947F, 0x10559441, 0x175C405D, 0x175BFB5D, 0x17405F5D, 0x10484941,
  0x1FD5557F, 0x001F6400, 0x1050B8CE, 0x0D2CA6B6, 0x0AD63910, 0x01381388,
  0x1D5D5361, 0x061FE373, 0x134F299C, 0x0DAA7235, 0x01C73AAC, 0x1F2EAE77,
  0x1F512219, 0x17B5A140, 0x13784BF7, 0x001A6D18, 0x1FCD2B5C, 0x10485310,
  0x1746F7FA, 0x174B7F8D, 0x1742FBFE, 0x104CC06D, 0x1FD7EA74,
};

#endif
