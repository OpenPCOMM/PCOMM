/* SPDX-License-Identifier: AGPL-3.0-only
 * INTERFACE-EXCEPTION.md permits its use in a program with another license.
 *
 * PCSAPI: functions to start, stop and query the sessions. PCSAPI32.DLL has
 * them. Link with pcscal32.lib.
 */
#ifndef OPENPCOMM_PCSAPI_H
#define OPENPCOMM_PCSAPI_H

#include <windows.h>

/* The state of a session. */
#define PCS_SESSION_STARTED 0x00000001
#define PCS_SESSION_ONLINE 0x00000002
#define PCS_SESSION_API_ENABLED 0x00000004

/* How the window of a new session shows. */
#define PCS_HIDE 0
#define PCS_SHOW 1
#define PCS_MINIMIZE 2
#define PCS_MAXIMIZE 3

/* What the emulator does with the profile of a session that stops. */
#define PCS_SAVE_AS_PROFILE 0
#define PCS_SAVE_ON_EXIT 1
#define PCS_NOSAVE_ON_EXIT 2

/* The return codes. */
#define PCS_SUCCESSFUL 0
#define PCS_INVALID_ID 1
#define PCS_USED_ID 2
#define PCS_INVALID_PROFILE 3
#define PCS_SYSTEM_ERROR 9

/* One session of a list. */
typedef struct tagSESSINFO {
  union {
    char ShortName;
    ULONG Id;
  } Name;
  ULONG Status;
} SESSINFO, *PSESSINFO;

/* A connection to a Telnet host. */
typedef struct tagCONNECTIONINFO {
  char hostName[63];
  char reserved[1];
  int portNumber;
  char luName[17];
  char reserved2[3];
  BOOL sslIndicator;
  char reserved3[256];
} CONNECTIONINFO, *PCONNECTIONINFO;

#ifdef __cplusplus
extern "C" {
#endif

/* Connect a session to its host. */
BOOL WINAPI pcsConnectSession(char session);
/* Disconnect a session from its host. */
BOOL WINAPI pcsDisconnectSession(char session);
/* Get the data of a connection. */
BOOL WINAPI pcsQueryConnectionInfo(char session, CONNECTIONINFO *info);
/* Return the bits PCS_SESSION_... of a session. */
ULONG WINAPI pcsQueryEmulatorStatus(char session);
/* Get the first sessions, not more than `count`. Returns the number of all
 * sessions. */
ULONG WINAPI pcsQuerySessionList(ULONG count, SESSINFO *sessions);
/* Get the path of the profile of a session. The buffer must have MAX_PATH
 * characters. */
BOOL WINAPI pcsQueryWorkstationProfile(char session, PSZ buffer);
/* Set the time after which an idle connection without an application of the
 * host stops. The time is in minutes, and 0 is for no limit. */
ULONG WINAPI pcsSetLinkTimeout(char session, USHORT minutes);
/* Start a session.
 *   profile  The file of the profile, with its extension.
 *   session  The letter, or a blank for the next free one.
 *   show     PCS_HIDE, PCS_SHOW, PCS_MINIMIZE or PCS_MAXIMIZE.
 */
ULONG WINAPI pcsStartSession(PSZ profile, char session, USHORT show);
/* Stop a session. The second parameter is one of PCS_SAVE_AS_PROFILE,
 * PCS_SAVE_ON_EXIT and PCS_NOSAVE_ON_EXIT. */
BOOL WINAPI pcsStopSession(char session, USHORT save);

#ifdef __cplusplus
}
#endif

#endif
