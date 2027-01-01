# The session window

Each session has one window. The title has the session letter, the name of
the profile and the screen size. Letters go from A to Z, then from a to z.
Thus, a maximum of 52 sessions can operate together.

All sessions operate in one program. If you start the program a second
time, the first program opens the profile and the second program stops.

## Start the program

    openpcomm.exe [PROFILE.ws | GROUP.opg]...

Without a file name, the program opens the session manager.

## Toolbar

The toolbar and the menus have the order of IBM Personal Communications.

| Button | Function |
| --- | --- |
| PrtScrn | Print the text of the screen on the default printer |
| Copy | Copy the text of the screen to the clipboard |
| Paste | Type the text of the clipboard at the cursor |
| Send, Recv | Send a file to the host, or receive one. Step 10 of the [roadmap](roadmap.md) |
| Display | Change the cursor and the rule lines |
| Color | Change the colors |
| Map | Change the functions of the keys. Step 8 |
| Record, Stop | Record a macro. Step 8 |
| Play, Quit | Play a macro. Step 8 |
| Clipbrd | Show the text of the clipboard |
| Index | Open the documentation in the web browser |

A grey button or a grey menu item has no function in this version.

Copy and PrtScrn use the full screen, because you cannot select a part of it
in this version. They do not include hidden text, for example a password.

When you paste, each new line of the text goes to the next input line. In a
VT session it is the Enter key. Control characters in the text have no
function. The paste stops if the cursor is not in an input field.

To hide the toolbar, clear `Appearance > Tool Bar > Show Tool Bar`.

## Keys

You cannot change the keys in this version. Step 8 of the
[roadmap](roadmap.md) adds that function.

These are the keys of a 3270 session:

| Key | Function |
| --- | --- |
| Enter, or the right Ctrl key alone | Enter |
| Left Ctrl key alone | Reset |
| Shift+Enter | New line |
| Tab, Shift+Tab | Next field, previous field |
| F1 to F12 | PF1 to PF12 |
| Shift+F1 to Shift+F12 | PF13 to PF24 |
| Page Up, or Alt+Insert | PA1 |
| Page Down, or Alt+Home | PA2 |
| Alt+Page Up | PA3 |
| Pause | Clear |
| Esc | Attn |
| Shift+Esc | SysReq |
| End | Erase to the end of the field |
| Alt+End | Erase all input |
| Insert | Insert mode |
| Shift+Insert | Dup |
| Shift+Home | Field mark |
| Ctrl+F3 | Cursor select |

A 5250 session has these differences:

| Key | Function |
| --- | --- |
| Right Ctrl key alone | Field Exit |
| Keypad + and keypad - | Field Plus, Field Minus |
| F1 to F12, Shift+F1 to Shift+F12 | Command keys 1 to 24 |
| Page Up | Roll Down |
| Page Down | Roll Up |
| Alt+Insert, Alt+Home | PA1, PA2 |
| Alt+F1 | Help |
| Ctrl+P | Print |
| Alt+Page Up | PA3 |

If you make an error in a 5250 session, the last row shows its number and
the reason. Press Reset, then continue. To get help from the host for the
error, press Help first.

The mouse moves the cursor. In a 5250 session it also selects choices,
presses buttons and moves scroll bars.

The keys of a VT session are in [The VT display](vt.md#keys). That page
also tells how the host prints and how you edit a screen before you send it. Shift+Page Up,
Shift+Page Down, the mouse wheel and the scroll bar show old rows.

The menu `Assist > Host Keys` also has the keys that a small keyboard does
not have.

## Profiles

A profile is a text file with the extension `.ws`. The program reads the
profiles of IBM Personal Communications. When it saves a profile, it
changes only the values that the user changed. It keeps all other lines.

| Section | Key | Value |
| --- | --- | --- |
| `Communication` | `Link` | `telnet3270`, `telnet5250` or `telnetvt` |
| `Communication` | `Session` | `3270`, `5250` or `VT` |
| `Communication` | `AutoConnect` | `Y` or `N` |
| `Telnet3270` | `HostName`, `HostPortNumber` | The host and the port |
| `Telnet3270` | `LUName` | One or more LU names |
| `Telnet3270` | `AutoReconnect` | `Y` or `N` |
| `Telnet3270` | `Security` | `Y` needs TLS. Refer to [Secure connections](security.md) |
| `3270` | `ScreenSize` | Rows and columns, for example `27x132` |
| `3270` | `HostCodePage` | For example `037` |

A 5250 session has the sections `Telnet5250` and `5250` with the same
keys. Its device names are in the key `WorkStationID`, and not in
`LUName`. The screen size is `24x80` or `27x132`.

A VT session has the sections `TelnetVT` and `VT`. Its screen size has a
maximum of 255 rows and 255 columns. Its other settings are in the section
`OpenPCOMM`. Refer to [The VT display](vt.md#settings).

The section `OpenPCOMM` has the settings that only this program uses:

| Key | Value |
| --- | --- |
| `TN3270E` | `N` prevents TN3270E |
| `AssociatedPrinter` | The printer device for a 5250 display |
| `Enhanced5250` | `N` prevents windows and controls from the host |
| `TLSStart` | `Connect` starts TLS first. `Telnet` waits until the host asks for it |
| `TLSTrust` | The SHA-256 fingerprint of a certificate that you always trust |
| `TLSIssuerFile` | A PEM file with more certificates of issuers |
| `TLSCertificate` | Your certificate: `auto`, a fingerprint from the Windows store, or `file:` and a path |
| `TLSOldVersions` | `Y` permits TLS 1.0 and TLS 1.1 |
| `ExpressLogon` | The host application for express logon |
| `SignOnUser` | The user name for automatic sign-on. The program does not save the password |
| `SignOnMethod` | `DES`, `SHA` or `KERBEROS`. Refer to [The 5250 display](5250.md) |
| `SignOnLibrary`, `SignOnMenu`, `SignOnProgram` | The first library, menu and program |
| `KeepAlive` | 0 is off. The values 1 and 2 are the methods in the `Link Parameters` dialog |
| `KeepAliveSeconds` | The time between signals |
| `Font`, `FontHeight`, `AutomaticFont` | The font. `AutomaticFont=Y` fills the window |
| `Cursor` | 0 underline, 1 half block, 2 block |
| `CursorBlink` | `Y` or `N` |
| `RuleLines` | 0 none, 1 horizontal, 2 vertical, 3 both |
| `Toolbar`, `StatusBar` | `Y` or `N` |
| `Color0` and higher | A color, `RRGGBB` in hexadecimal |
| `Window` | Left, top, width and height |

The program does not open a profile that it cannot use safely. It shows
the reason. These profiles have:

- A different link, for example SNA.
- A printer session.

The DOS program and the web page also refuse a profile with `Security=Y`.
They do not have TLS, and they must not connect without the security that
the profile asks for.

The key names come from public documents. No test has used a profile from
a real installation at this time.

## Groups

A group is a text file with the extension `.opg`. Paths can be relative
to the group file.

    [Group]
    Session1=payroll.ws
    Session2=test.ws

To make a group, start the sessions, then select `Save as Group` in the
session manager.

## Paint time

The view compares the screen with the last picture and paints only the
cells that changed. To measure the time for a full screen:

    openpcomm.exe /measure-paint PROFILE.ws RESULT.txt

Results for a full screen in Wine 9.0, on a virtual display:

| Build | Screen | Time |
| --- | --- | --- |
| `win7-x64` | 3270, 27 x 132 | 1.2 ms |
| `win32-picolibc` | 3270, 27 x 132 | 4.0 ms |
| `win7-x64` | VT, 24 x 80 | 2.3 ms |
| `win7-x64` | VT, 24 x 80, bitmap font | 3.3 ms |

## Windows 95

The 32-bit program contains some calls to Unicode functions that do
nothing on Windows 95. They come from MFC. In the source of MFC, these
calls are in tooltips for Windows NT, in `CStringW::LoadString` and in
OLE. The program does not use them on Windows 95. A test on a real
Windows 95 system must confirm this.
