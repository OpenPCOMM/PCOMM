/* SPDX-License-Identifier: AGPL-3.0-only
 *
 * Writes "Hello World!" into the first field of a session and does Enter.
 *
 *   hello [session letter]
 */
#include <stdio.h>
#include <string.h>

#include "hapi_c.h"

/* Do a function and show an error.
 *   function  The number of the function.
 *   data      The data string.
 *   length    The length of the data string.
 * Returns the return code. */
static int call(int function, char *data, int length) {
  int code = 0;
  hllapi(&function, data, &length, &code);
  if (code != HARC_SUCCESS) {
    printf("Function %d gives the code %d.\n", function, code);
  }
  return code;
}

int main(int argc, char **argv) {
  char none[1] = "";
  char keys[] = "@0Hello World!@E"; /* Home, the text, and Enter. */
  struct HLDConnectPS session;
  int code;

  memset(&session, 0, sizeof session);
  session.stps_shortname = argc > 1 ? argv[1][0] : 'A';
  if (call(HA_RESET_SYSTEM, none, 0) != HARC_SUCCESS) {
    return 1;
  }
  code = call(HA_CONNECT_PS, (char *)&session, sizeof session);
  if (code != HARC_SUCCESS && code != HARC_BUSY && code != HARC_LOCKED) {
    return 1;
  }
  code = call(HA_SENDKEY, keys, (int)strlen(keys));
  call(HA_DISCONNECT_PS, none, 0);
  return code == HARC_SUCCESS ? 0 : 1;
}
