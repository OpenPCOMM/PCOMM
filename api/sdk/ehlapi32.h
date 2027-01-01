/* SPDX-License-Identifier: AGPL-3.0-only
 * INTERFACE-EXCEPTION.md permits its use in a program with another license.
 *
 * The standard interface of EHLLAPI: EHLAPI32.DLL. The numbers have 16 bits,
 * and each thread has its own connection. Link with ehlapi32.lib.
 */
#ifndef OPENPCOMM_EHLAPI32_H
#define OPENPCOMM_EHLAPI32_H

#include <windows.h>

#include "ehlapi_codes.h"

/* The ordinal number of the function in the DLL. */
#define ord_hllapi 1

#ifdef __cplusplus
extern "C" {
#endif

/* Do a function.
 *   function  The number of the function.
 *   data      The data string.
 *   length    The length of the data string.
 *   position  The position on the screen. Gets the return code.
 */
long WINAPI hllapi(LPWORD function, LPSTR data, LPWORD length, LPWORD position);

#ifdef __cplusplus
}
#endif

#endif
