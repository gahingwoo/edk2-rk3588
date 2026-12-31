/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* The setup options, for the test to change: over the board's PCDs. */
extern unsigned int  gOptMode, gOptOn;

#undef _PCD_GET_MODE_32_PcdConfigTableMode
#define _PCD_GET_MODE_32_PcdConfigTableMode  gOptMode
#undef _PCD_GET_MODE_8_PcdAcpiSdioWifi
#define _PCD_GET_MODE_8_PcdAcpiSdioWifi  gOptOn
