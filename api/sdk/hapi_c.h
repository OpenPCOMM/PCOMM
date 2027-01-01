/* SPDX-License-Identifier: AGPL-3.0-only
 * INTERFACE-EXCEPTION.md permits its use in a program with another license.
 *
 * The enhanced interface of EHLLAPI: PCSHLL32.DLL. The numbers have 32 bits,
 * and all threads of a program use one connection. Link with pcscal32.lib.
 *
 * The structures have the data strings of the functions.
 */
#ifndef OPENPCOMM_HAPI_C_H
#define OPENPCOMM_HAPI_C_H

#include <windows.h>

#include "ehlapi_codes.h"

/* The ordinal number of the function in the DLL. */
#define ord_hllapi 1

#pragma pack(push, 1)

/* Connect Presentation Space (1). */
struct HLDConnectPS {
  unsigned char stps_shortname;
  char reserved[3];
};

/* Query Sessions (10): one item for each session. */
struct HLDQuerySession {
  unsigned char qses_shortname;
  char reserved1[3];
  char qses_longname[8];
  unsigned char qses_sestype;
  char reserved2[1];
  unsigned short qses_pssize;
};

/* Query Session Status (22). */
struct HLDQuerySessionStatus {
  unsigned char qsst_shortname;
  char reserved1[3];
  char qsst_longname[8];
  unsigned char qsst_sestype;
  unsigned char qsst_char;
  unsigned short qsst_ps_rows;
  unsigned short qsst_ps_cols;
  unsigned short qsst_codepage;
};

/* Window Status (104), to set or to query the window. */
struct HLDPMWindowStatus {
  unsigned char cwin_shortname;
  char reserved1[3];
  unsigned char cwin_option;
  char reserved2[1];
  unsigned short cwin_flags;
  int cwin_xpos;
  int cwin_ypos;
  int cwin_xsize;
  int cwin_ysize;
  unsigned int cwin_behind;
};

#pragma pack(pop)

#ifdef __cplusplus
extern "C" {
#endif

/* Do a function.
 *   function  The number of the function.
 *   data      The data string.
 *   length    The length of the data string.
 *   position  The position on the screen. Gets the return code.
 */
long WINAPI hllapi(int *function, char *data, int *length, int *position);

#ifdef __cplusplus
}
#endif

#endif
