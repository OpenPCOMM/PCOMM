/* SPDX-License-Identifier: AGPL-3.0-only
 *
 * Tests the DLLs with the program and with the host of tools/host-files.py.
 * It uses only the files that other programmers get.
 *
 *   interface_test PROFILE
 *
 * Use tools/interface-smoke.sh to start it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hapi_c.h"
#include "pcsapi.h"
#include "uuccprb.h"
#include "whllapi.h"

static int failures;

/* Show an error if a value is not correct. */
#define CHECK_EQ(actual, expected) check(__LINE__, #actual, (long)(actual), (long)(expected))
static void check(int line, const char *text, long actual, long expected) {
  if (actual != expected) {
    printf("line %d: %s is %ld, not %ld\n", line, text, actual, expected);
    ++failures;
  }
}

static char data[8000];
static int length;

/* Do a function of the enhanced interface. The parameter `size` is the length
 * of the text, or -1 for the length of a C string. */
static int enhanced(int function, const char *text, int size) {
  int code = 0;
  length = size < 0 ? (int)strlen(text) : size;
  memcpy(data, text, size < 0 ? (size_t)length + 1 : (size_t)size);
  hllapi(&function, data, &length, &code);
  return code;
}

/* Wait for a text on the screen. Returns its position, or 0. */
static int wait_for(const char *text) {
  int i;
  for (i = 0; i < 100; ++i) {
    enhanced(HA_WAIT, "", 0);
    if (enhanced(HA_SEARCH_PS, text, -1) == HARC_SUCCESS) {
      return length;
    }
    Sleep(50);
  }
  printf("The screen does not have \"%s\".\n", text);
  ++failures;
  return 0;
}

/* Do the messages of this thread until one has the number `message`. */
static int wait_message(MSG *message, UINT number) {
  const DWORD start = GetTickCount();
  while (GetTickCount() - start < 10000) {
    if (PeekMessageA(message, NULL, 0, 0, PM_REMOVE)) {
      if (message->message == number) {
        return 1;
      }
      DispatchMessageA(message);
    } else {
      Sleep(10);
    }
  }
  return 0;
}

/* PCSAPI: start a session and read its data. */
static void test_start(char *profile) {
  SESSINFO list[2];
  CONNECTIONINFO info;
  char path[MAX_PATH];
  int i;

  CHECK_EQ(pcsQuerySessionList(0, NULL), 0);
  CHECK_EQ(pcsStartSession("no-such-file.ws", 'A', PCS_SHOW), PCS_INVALID_PROFILE);
  CHECK_EQ(pcsStartSession(profile, '5', PCS_SHOW), PCS_INVALID_ID);
  CHECK_EQ(pcsStartSession(profile, 'A', PCS_SHOW), PCS_SUCCESSFUL);
  CHECK_EQ(pcsStartSession(profile, 'A', PCS_SHOW), PCS_USED_ID);
  for (i = 0; i < 200 && !(pcsQueryEmulatorStatus('A') & PCS_SESSION_ONLINE); ++i) {
    Sleep(50);
  }
  CHECK_EQ(pcsQueryEmulatorStatus('A'), PCS_SESSION_STARTED | PCS_SESSION_ONLINE | PCS_SESSION_API_ENABLED);
  CHECK_EQ(pcsQueryEmulatorStatus('B'), 0);
  CHECK_EQ(pcsQuerySessionList(2, list), 1);
  CHECK_EQ(list[0].Name.Id, 'A');
  CHECK_EQ(pcsQueryConnectionInfo('A', &info), TRUE);
  CHECK_EQ(strcmp(info.hostName, "127.0.0.1"), 0);
  CHECK_EQ(info.sslIndicator, 0);
  CHECK_EQ(pcsQueryWorkstationProfile('A', path), TRUE);
  CHECK_EQ(lstrcmpiA(strrchr(path, '\\') + 1, strrchr(profile, '\\') ? strrchr(profile, '\\') + 1 : profile), 0);
  CHECK_EQ(pcsSetLinkTimeout('A', 5), PCS_SUCCESSFUL);
}

/* The enhanced interface: keys, the screen and a file transfer. */
static void test_enhanced(void) {
  const struct HLDConnectPS session = {'A', {0}};
  struct HLDQuerySessionStatus status;
  int place;

  CHECK_EQ(sizeof status, 20);
  CHECK_EQ(enhanced(HA_RESET_SYSTEM, "", 0), HARC_SUCCESS);
  CHECK_EQ(enhanced(HA_COPY_PS, "", 0), HARC_INVALID_PS);
  CHECK_EQ(enhanced(HA_CONNECT_PS, (const char *)&session, sizeof session), HARC_SUCCESS);
  place = wait_for("READY");
  CHECK_EQ(place, 162);
  CHECK_EQ(enhanced(HA_COPY_PS, "", 0), HARC_SUCCESS);
  CHECK_EQ(memcmp(data + 1, "OPENPCOMM TEST HOST", 19), 0);
  CHECK_EQ(enhanced(HA_SENDKEY, "@0hello@E", -1), HARC_SUCCESS);
  wait_for("COMMAND HELLO NOT FOUND");
  CHECK_EQ(enhanced(HA_QUERY_SESSION_STATUS, "A\0\0\0                ", sizeof status), HARC_SUCCESS);
  memcpy(&status, data, sizeof status);
  CHECK_EQ(status.qsst_ps_rows, 24);
  CHECK_EQ(status.qsst_ps_cols, 80);
  CHECK_EQ(status.qsst_sestype, 'D');

  enhanced(HA_SET_SESSION_PARMS, "QUIET", -1);
  CHECK_EQ(enhanced(HA_SEND_FILE, "sent.txt A:sent (ASCII CRLF", -1), HARC_FT_COMPLETE);
  CHECK_EQ(enhanced(HA_RECEIVE_FILE, "back.txt A:sent (ASCII CRLF", -1), HARC_FT_COMPLETE);
  CHECK_EQ(enhanced(HA_RECEIVE_FILE, "back.txt A:none (ASCII CRLF", -1), 17);
  CHECK_EQ(enhanced(HA_DISCONNECT_PS, "", 0), HARC_SUCCESS);
}

/* The standard interface, with the function from the DLL. */
static void test_standard(void) {
  typedef long(WINAPI * Function)(LPWORD, LPSTR, LPWORD, LPWORD);
  const HMODULE module = LoadLibraryA("EHLAPI32.DLL");
  const Function call = module ? (Function)(void *)GetProcAddress(module, "hllapi") : NULL;
  WORD function = 1, size = 1, code = 0;

  CHECK_EQ(call != NULL, 1);
  if (call == NULL) {
    return;
  }
  CHECK_EQ((void *)call == (void *)GetProcAddress(module, MAKEINTRESOURCEA(1)), 1);
  strcpy(data, "A");
  call(&function, data, &size, &code);
  CHECK_EQ(code, 0);
  function = 10; /* Query Sessions */
  size = 12;
  call(&function, data, &size, &code);
  CHECK_EQ(code, 0);
  CHECK_EQ(size, 1);
  CHECK_EQ(data[0], 'A');
  function = 2;
  call(&function, data, &size, &code);
  CHECK_EQ(code, 0);
}

static int hook_calls;

/* A blocking hook that stops the function at the third call. */
static BOOL CALLBACK stop_hook(void) {
  CHECK_EQ(WinHLLAPIIsBlocking(), TRUE);
  if (++hook_calls == 3) {
    CHECK_EQ(WinHLLAPICancelBlockingCall(), WHLLOK);
  }
  return TRUE;
}

/* WinHLLAPI: the functions that do not wait, and the blocking hook. */
static void test_windows(void) {
  const HWND window = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
  const UINT done = RegisterWindowMessageA("WinHLLAPIAsync");
  const UINT transferred = RegisterWindowMessageA("WinHLLAPIAsyncFileTransfer");
  WHLLAPIDATA about;
  WORD function, size, code;
  HANDLE task;
  MSG message;

  CHECK_EQ(WinHLLAPIStartup(MAKEWORD(2, 0), &about), WHLLVERNOTSUPPORTED);
  CHECK_EQ(WinHLLAPIStartup(MAKEWORD(1, 1), &about), WHLLOK);
  function = 1;
  size = 1;
  strcpy(data, "A");
  WinHLLAPI(&function, data, &size, &code);
  CHECK_EQ(code, WHLLOK);

  /* Wait. */
  function = 4;
  task = WinHLLAPIAsync(window, &function, data, &size, &code);
  CHECK_EQ(code, WHLLOK);
  CHECK_EQ(wait_message(&message, done), 1);
  CHECK_EQ((WORD)message.wParam, (WORD)(ULONG_PTR)task);
  CHECK_EQ(LOWORD(message.lParam), 4);
  CHECK_EQ(HIWORD(message.lParam), WHLLOK);
  CHECK_EQ(WinHLLAPICancelAsyncRequest(task, 4), WHLLALREADY);
  CHECK_EQ(WinHLLAPICancelAsyncRequest((HANDLE)9999, 4), WHLLINVALID);

  /* Host notification. */
  function = 23;
  size = 256;
  memcpy(data, "AA    B", 8);
  task = WinHLLAPIAsync(window, &function, data, &size, &code);
  CHECK_EQ(code, WHLLOK);
  function = 3;
  strcpy(data, "@0more@E");
  size = 8;
  code = 0;
  WinHLLAPI(&function, data, &size, &code);
  CHECK_EQ(code, WHLLOK);
  CHECK_EQ(wait_message(&message, done), 1);
  CHECK_EQ((WORD)message.wParam, (WORD)(ULONG_PTR)task);
  CHECK_EQ(LOWORD(message.lParam), 23);
  CHECK_EQ(WinHLLAPICancelAsyncRequest(task, 23), WHLLOK);

  /* File transfer. */
  function = 4;
  WinHLLAPI(&function, data, &size, &code);
  function = 9;
  strcpy(data, "QUIET");
  size = 5;
  WinHLLAPI(&function, data, &size, &code);
  function = 91;
  strcpy(data, "back2.txt A:sent (ASCII CRLF");
  size = (WORD)strlen(data);
  code = 0;
  task = WinHLLAPIAsync(window, &function, data, &size, &code);
  CHECK_EQ(task != NULL, 1);
  do {
    CHECK_EQ(wait_message(&message, transferred), 1);
  } while (message.message == transferred && LOBYTE(message.wParam) == 0);
  CHECK_EQ(HIBYTE(message.wParam), 'A');
  CHECK_EQ(message.lParam, WHLLFTXCOMPLETE);

  /* The hook stops a pause of 20 seconds. */
  WinHLLAPISetBlockingHook((FARPROC)(void *)stop_hook);
  function = 18;
  size = 40;
  code = 0;
  WinHLLAPI(&function, data, &size, &code);
  CHECK_EQ(code, WHLLCANCEL);
  CHECK_EQ(hook_calls, 3);
  WinHLLAPIUnhookBlockingHook();
  CHECK_EQ(WinHLLAPIIsBlocking(), FALSE);
  CHECK_EQ(WinHLLAPICancelBlockingCall(), WHLLINVALID);
  CHECK_EQ(WinHLLAPICleanup(), TRUE);
  DestroyWindow(window);
}

/* SRPI: the codes for requests with errors, and for a host without ECF. */
static void test_srpi(void) {
  UERCPRB request;
  char buffer[10];

  CHECK_EQ(sizeof request, 22 + 5 * sizeof(char *));
  memset(&request, 1, sizeof request);
  init_send_req_parms(&request);
  CHECK_EQ(request.uerqdatal, 0);
  request.uerserver = "SERVER  ";
  CHECK_EQ(send_request(&request), UERERRT1START);
  CHECK_EQ(request.uerretcode, UERERRT1START);
  request.uerqdatal = 5;
  CHECK_EQ(send_request(&request), UERERRT1QDAD);
  request.uerqdataad = buffer;
  request.uerqparml = 32764;
  CHECK_EQ(send_request(&request), UERERRT1QPLEN);
  request.uerqparml = 0;
  request.uerserver = "SER VER ";
  CHECK_EQ(send_request(&request), UERERRT1SERV);
  CHECK_EQ(send_request(NULL), UERERRT1INVCPRB);
}

int main(int argc, char **argv) {
  if (argc != 2) {
    printf("interface_test PROFILE\n");
    return 2;
  }
  setvbuf(stdout, NULL, _IONBF, 0);
  printf("PCSAPI\n");
  test_start(argv[1]);
  printf("The enhanced interface\n");
  test_enhanced();
  printf("The standard interface\n");
  test_standard();
  printf("WinHLLAPI\n");
  test_windows();
  printf("SRPI\n");
  test_srpi();
  CHECK_EQ(pcsDisconnectSession('A'), TRUE);
  CHECK_EQ(pcsStopSession('A', PCS_NOSAVE_ON_EXIT), TRUE);
  CHECK_EQ(pcsQueryEmulatorStatus('A'), 0);
  printf("%d failed checks\n", failures);
  return failures ? 1 : 0;
}
