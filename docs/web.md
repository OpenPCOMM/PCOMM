# The web page

The web page is OpenPCOMM in a browser. It has 3270 and 5250 display
sessions. The page is at <https://openpcomm.github.io/terminal/>.

A browser cannot open a Telnet connection. Thus, each user starts a small
program, the [gateway](https://github.com/OpenPCOMM/gateway). The gateway
connects the page to the hosts that the user permits.

## Use the page

1. Get the [gateway](https://github.com/OpenPCOMM/gateway/releases).
2. Start it with the name of your host:

       openpcomm-gateway mainframe.example.com

3. Open the page, type the same host, and select `Connect`. Chrome and
   Edge ask if the page can use the local network. Permit it.

The gateway has the same page at <http://127.0.0.1:8023>. Use that address
if the browser blocks the connection. Safari usually blocks it.

Each browser tab has one session. The browser keeps saved sessions in its
storage for the address of the page. Thus, the public page and the page
of the gateway have different lists. To move a session, save it as a
`.ws` file and open the file on the other page.

## Keys

The keys are those of the standard layout of [the keyboard](keyboard.md),
with these differences:

- The browser or the operating system keeps some keys, for example F11 on
  macOS and Ctrl+W. Use the buttons below the screen for these functions.
- There is no keyboard setup. The page does not use the keyboard file of a
  session.
- The right mouse button opens the menu of the browser.
- To copy text, select it with the mouse, then press Ctrl+C. Ctrl+V types
  text. Each new line of the text goes to the next input row.

## Limits

- The page cannot open a profile with `Security=Y`. To use TLS, type the
  host in the form and start the gateway with `tls://HOST`. The title bar
  tells if the gateway encrypts the connection to the host.
- There are no macros, no printing and no file transfer.
- Tests used Chromium 159 and test hosts on Linux. No test has used a
  different browser or a real host.

## Parts

| Part | Contents |
| --- | --- |
| `core`, `link/src/connection.cpp` | The same emulator as in the Windows program, as WebAssembly |
| `web/src/web_link.cpp` | `WebLink`, a `Link` that uses a WebSocket of the page |
| `web/src/web_session.cpp` | `WebSession`, one session with simple types for JavaScript |
| `web/src/bindings.cpp` | The functions that JavaScript can call |
| `web/page/terminal.js` | One session with its socket and its view |
| `web/page/screen_view.js` | The screen as text in the page |
| `web/page/keyboard.js` | Keys, text, and the keyboards of phones |
| `web/page/app.js` | The form, the saved sessions and the state |

The page has no packages and no code from a different server. Its security
policy permits connections only to this computer.

## Protocol of the gateway

The page opens `ws://127.0.0.1:8023/connect?host=HOST&port=PORT` with the
WebSocket protocol `openpcomm.v1`.

1. The gateway connects to the host. Then it sends one text message,
   `{"secure":true}` or `{"secure":false}`. The value is `true` if the
   gateway uses TLS to the host.
2. After that, binary messages carry the Telnet bytes in the two
   directions.
3. At the end, the gateway closes the WebSocket. The reason is a text for
   the user.

| Close code | Cause |
| --- | --- |
| 4001 | The gateway does not permit the host |
| 4002 | There is no connection to the host |
| 4003 | The host ended the connection |
| 4004 | There are too many sessions |

## Paint time

The view makes new elements only for the rows that changed. These are the
times for a full 27 x 132 screen with 297 fields in Chromium 159:

| Work | Time |
| --- | --- |
| Do the data stream | 0.1 ms |
| Make the elements | 1.7 ms |
| Lay out the page | 4.7 ms |

## Release

1. Change the number in `web/VERSION`. After the merge, CI makes the
   release `web-vVERSION`.
2. In the gateway repository, change `page-version.txt`.

The public page does not wait for a release. Each day, the website gets the
page of the [latest build](building.md#the-latest-build).
