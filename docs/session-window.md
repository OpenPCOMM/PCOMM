# The session window

Each session has one window. The title has the session letter, the name of
the profile and the screen size. Letters go from A to Z, then from a to z.
Thus, a maximum of 52 sessions can operate together.

All sessions operate in one program. If you start the program a second
time, the first program opens the profile and the second program stops.
On macOS and Linux, the second program continues, with its own sessions.

## Start the program

    openpcomm.exe [PROFILE.ws | GROUP.opg | BATCH.bch]... [OPTIONS]

On Linux, the name of the program is `openpcomm`. On macOS, open OpenPCOMM
in the Applications folder.

Without a file name, the program opens the session manager. `File > Recent
Profiles` has the last ten files that you opened.
[Start options and batch files](start-details.md) has the options.

## The window

| To do this | Select |
| --- | --- |
| Use the full display, or go back to the window | `Appearance > Full Screen`, or press Alt+Enter |
| Change the title, the icon and the parts of the window | `Appearance > Window Setup` |
| Hide the window while the session continues | `Window > Hide` |
| Show a hidden window | `Window > Show` |
| Save the places and the fonts of all windows | `Window > Setup View` |
| Use the saved places again | `Window > View` |
| Connect the session to a different host | `Communication > Quick Connect` |

If you hide the menu bar, the menu of the title bar shows it again. Press
Alt+Space to open that menu. The menu key of the keyboard opens a menu with the
most important commands. To use the right mouse button for it, refer to
[The mouse and the keypad](mouse.md).

In a session with Arabic or Hebrew, Alt+Enter changes the direction of the
screen. Use the menu for the full screen.

## Toolbar

The toolbar and the menus have the order of IBM Personal Communications.

| Button | Function |
| --- | --- |
| PrtScrn | Print the text of the screen. Refer to [Print](printing.md) |
| Copy | Copy the marked block, or the full screen |
| Paste | Type the text of the clipboard at the cursor |
| Send, Recv | Send a file to the host, or receive one. Refer to [File transfer](transfer.md) |
| Display | Change the cursor, the rule lines and the sound |
| Color | Change the colors |
| Map | Change the functions of the keys. Refer to [The keyboard](keyboard.md) |
| Record, Stop | Record a macro. Refer to [Macros](macros.md) |
| Play, Quit | Play a macro |
| Clipbrd | Show the text of the clipboard |
| Index | Open the help |

A grey button or a grey menu item is not available now. An administrator can
also lock it.

[Copy and paste](edit.md) tells how to mark a block and how text goes into
the input fields. PrtScrn uses the full screen. Copy and PrtScrn do not
include hidden text, for example a password.

To hide the toolbar, clear `Appearance > Tool Bar > Show Tool Bar`.

### Change the toolbar

Press the right mouse button on the toolbar, then select `Tool Bar Setup`. You
can add, move and delete buttons. You can also make your own buttons: each one
presses a key, types a text or plays a macro. `Tool Bar Style` selects pictures,
text or both.

The program keeps the buttons in a file, thus more than one session can use the
same toolbar. Save the profile to keep the changes for the next start.
[Toolbar details](toolbar-details.md) has the format of the file.

## Help

Press F1 or select `Help` in a window to see the page for this window. In a
session, F1 is a key of the host, thus use the menu `Help`. The help is in the
program and needs no network. It is in English only.

## Keys

To see the keys of each session and to change them, refer to
[The keyboard](keyboard.md).

If you make an error in a 5250 session, the last row shows its number and
the reason. Press Reset, then continue. To get help from the host for the
error, press Help first.

A click moves the cursor. If you move the mouse while the button is down, you
mark a block. In a 5250 session a click also selects choices, presses buttons
and moves scroll bars. [The mouse and the keypad](mouse.md) tells how to use the
right mouse button, and the words on the screen that operate as buttons.

The keys of a VT session are in [The VT display](vt.md#keys). That page
also tells how the host prints and how you edit a screen before you send
it. Shift+Page Up, Shift+Page Down, the mouse wheel and the scroll bar show
old rows.

The menu `Assist > Host Keys` also has the keys that a small keyboard does
not have.

## Profiles

A profile is a text file with the extension `.ws`. The program reads the
profiles of IBM Personal Communications. When it saves a profile, it
changes only the values that the user changed. It keeps all other lines.

| Section | Key | Value |
| --- | --- | --- |
| `Communication` | `Link` | `telnet3270`, `telnet5250` or `telnetvt`. [SNA](sna-details.md#the-profile) has different values |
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

The keys for the keyboard are in [Keyboard details](keyboard-details.md#the-profile).
The ones for copy and paste are in [Edit details](edit-details.md#the-profile),
and the one for macros is in [Macro details](macros-details.md#the-profile).

The section `OpenPCOMM` has the settings that only this program uses:

| Key | Value |
| --- | --- |
| `SessionType` | `Printer` for a [printer session](host-printing-details.md#the-profile) |
| `TN3270E` | `N` prevents TN3270E |
| `HostGraphics` | `N` prevents [graphics and symbols](graphics.md) of a 3270 host |
| `AssociatedPrinter` | The printer device for a 5250 display |
| `PrinterSession` | The profile of the [printer session](host-printing-details.md#the-printer-of-a-display-session) that starts with the display |
| `PrinterSessionCloses` | `N` keeps the printer session open when the display closes |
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
| `Toolbar`, `StatusBar`, `MenuBar` | `Y` or `N` |
| `Sound` | `N` prevents the sound for the alarm of the host |
| `Title` | Your title for the window |
| `TitleLetter`, `TitleSize`, `TitleHost` | `N` removes this part of the title |
| `IconFile` | An icon file for the window |
| `FullScreen`, `FullScreenBars` | `Y` starts with a full screen, and `Y` keeps the bars on it |
| `ToolbarFile`, `ToolbarStyle` | Refer to [Toolbar details](toolbar-details.md) |
| `Color0` and higher | A color, `RRGGBB` in hexadecimal |
| `Window` | Left, top, width and height |
| `Print...` | Refer to [Print details](printing-details.md) |

The program does not open a profile that it cannot use safely. It shows
the reason. These profiles have:

- A different type of session or link.
- LU 6.2 without the complete SNA names of the two nodes.

The DOS program and the web page also refuse a printer session, an SNA
connection and a profile with `Security=Y`. They do not have TLS, and they must not connect without the
security that the profile asks for.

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

The program also starts the batch files of IBM Personal Communications. Refer to
[Start options and batch files](start-details.md#batch-files).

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
