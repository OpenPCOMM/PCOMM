/* SPDX-License-Identifier: AGPL-3.0-only
 * INTERFACE-EXCEPTION.md permits its use in a program with another license.
 *
 * The WinHLLAPI interface: WHLAPI32.DLL. Link with whlapi32.lib.
 */
#ifndef OPENPCOMM_WHLLAPI_H
#define OPENPCOMM_WHLLAPI_H

#include <windows.h>

/* The return codes. */
#define WHLLOK 0
#define WHLLNOTCONNECTED 1
#define WHLLPARAMETERERROR 2
#define WHLLFTXCOMPLETE 3
#define WHLLFTXSEGMENTED 4
#define WHLLPSBUSY 4
#define WHLLINHIBITED 5
#define WHLLFILENOTFOUND 5
#define WHLLTRUNCATED 6
#define WHLLPOSITIONERROR 7
#define WHLLNOTAVAILABLE 8
#define WHLLSYSERROR 9
#define WHLLNOTSUPPORTED 10
#define WHLLUNAVAILABLE 11
#define WHLLPSENDED 12
#define WHLLUNDEFINEDKEY 20
#define WHLLOIAUPDATE 21
#define WHLLPSUPDATE 22
#define WHLLBOTHUPDATE 23
#define WHLLNOFIELD 24
#define WHLLNOKEYSTROKES 25
#define WHLLPSCHANGED 26
#define WHLLTRANSABORTED 27
#define WHLLZEROLENFIELD 28
#define WHLLKEYOVERFLOW 31
#define WHLLFTXCOMPLETECICS 101

/* The return codes of the functions that only WinHLLAPI has. */
#define WHLLALREADY 0xF000
#define WHLLINVALID 0xF001
#define WHLLCANCEL 0xF002
#define WHLLSYSNOTREADY 0xF003
#define WHLLVERNOTSUPPORTED 0xF004

#define WHLLDESCRIPTION_LEN 127

/* Data about this DLL. */
typedef struct tagWHLLAPIDATA {
  WORD wVersion;
  char szDescription[WHLLDESCRIPTION_LEN + 1];
} WHLLAPIDATA, *PWHLLAPIDATA, FAR *LPWHLLAPIDATA;

#ifdef __cplusplus
extern "C" {
#endif

/* Do a function of EHLLAPI. The parameters have the data of the standard
 * interface. */
void WINAPI WinHLLAPI(LPWORD function, LPSTR data, LPWORD length, LPWORD position);

/* Start the function 4, 23, 41, 50, 90 or 91 and do not wait. The window gets
 * the message "WinHLLAPIAsync", or "WinHLLAPIAsyncFileTransfer" for the
 * functions 90 and 91. Returns the number of the task, or 0. */
HANDLE WINAPI WinHLLAPIAsync(HWND window, LPWORD function, LPSTR data, LPWORD length, LPWORD code);
/* Stop a task. */
int WINAPI WinHLLAPICancelAsyncRequest(HANDLE task, WORD function);

/* Start the use of the DLL with the version 1.0 or 1.1. */
int WINAPI WinHLLAPIStartup(WORD version, LPWHLLAPIDATA data);
/* End the use of the DLL by this thread. */
BOOL WINAPI WinHLLAPICleanup(void);

/* Return TRUE while a function of this thread waits. */
BOOL WINAPI WinHLLAPIIsBlocking(void);
/* Set the function that handles messages while this thread waits. Returns the
 * old one. */
FARPROC WINAPI WinHLLAPISetBlockingHook(FARPROC hook);
/* Use the usual function for messages again. */
BOOL WINAPI WinHLLAPIUnhookBlockingHook(void);
/* Stop the function that waits. */
int WINAPI WinHLLAPICancelBlockingCall(void);

#ifdef __cplusplus
}
#endif

#endif
