/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* The setup options, for the test to change: over the board's PCDs. */
extern unsigned int  gOptMode, gOptOn;

#undef _PCD_GET_MODE_32_PcdConfigTableMode
#define _PCD_GET_MODE_32_PcdConfigTableMode  gOptMode
#undef _PCD_GET_MODE_8_PcdAcpiGpu
#define _PCD_GET_MODE_8_PcdAcpiGpu   gOptOn
#undef _PCD_GET_MODE_8_PcdAcpiNpu
#define _PCD_GET_MODE_8_PcdAcpiNpu   gOptOn
#undef _PCD_GET_MODE_8_PcdAcpiVdec
#define _PCD_GET_MODE_8_PcdAcpiVdec  gOptOn
#undef _PCD_GET_MODE_8_PcdAcpiVenc
#define _PCD_GET_MODE_8_PcdAcpiVenc  gOptOn
#undef _PCD_SET_MODE_8_S_PcdAcpiGpu
#define _PCD_SET_MODE_8_S_PcdAcpiGpu(Value)  (gOptOn = (Value), EFI_SUCCESS)
