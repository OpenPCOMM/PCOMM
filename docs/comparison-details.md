# Comparison details

This page is for administrators and developers. The user page is
[Move from IBM Personal Communications](comparison.md).

We compared OpenPCOMM with the public manuals of IBM Personal Communications. The
[sources](#sources) are at the end of this page. We did not compare the two programs
with a production host.

- **Yes**: the function is there. Small differences can be in the details page.
- **Different**: you can do the same work in a different way.
- **No**: the function is not there.

## Sessions and windows

| Function | OpenPCOMM | Notes |
| --- | --- | --- |
| 3270, 5250 and VT displays | Yes | [5250](5250.md), [VT](vt.md) |
| 3270 and 5250 printers | Yes | [Print jobs of a host](host-printing.md) |
| Session manager | Yes | It shows one list. It does not have different views |
| 52 sessions, letters A to Z and a to z | Yes | |
| Batch files and command options | Yes | [Start options](start-details.md) |
| Edit a batch file | Different | Save a [group](session-window.md#groups), or use a text editor |
| Views, hide, show and jump | Yes | |
| Full screen, hidden menu bar, window title and icon | Yes | `Appearance > Window Setup` |
| Quick Connect bar | Different | `Communication > Quick Connect` opens a window |
| Toolbar with your own buttons and pictures | Yes | The file has a [different format](toolbar-details.md) |
| Your own menus | Different | Use the toolbar, or [policies](policies.md) to lock menu items |
| Expanded information area | No | The status bar has the most important information |
| Sound on or off | Yes | `Appearance > Display Setup` |
| Your own sounds, and a visual signal for a sound | No | |
| Session in a document (OLE) | No | |
| Question before the computer sleeps | No | `AutoReconnect` connects again after sleep |

## Keyboard, mouse and edit

| Function | OpenPCOMM | Notes |
| --- | --- | --- |
| Keyboard setup and keyboard files | Yes | [The keyboard](keyboard.md) |
| Popup keypad, mouse setup and hotspots | Yes | The files have a [different format](mouse-details.md#the-files) |
| Field inheritance keys for colors and highlighting | No | |
| Keys for APL, word wrap, document mode and the graphics cursor | No | A 5250 host can still ask for word wrap |
| Text Assist keys for OfficeVision/400 | No | |
| Copy, append, cut, paste and undo | Yes | [Copy and paste](edit.md) |
| Copy Link and Paste Link (DDE) | Different | `Copy Link` operates. `Paste Link` is for the other program |
| Tables as cells for a spreadsheet | Yes | |
| Scratch pad | No | Use a text editor |

## Macros and programs

| Function | OpenPCOMM | Notes |
| --- | --- | --- |
| Record and play macros, VBScript | Yes | VBScript operates on Windows only |
| Express logon | Yes | For 3270 sessions |
| Convert a macro to XML or VBScript | No | |
| EHLLAPI, WinHLLAPI, PCSAPI and DDE | Yes | [Programming interfaces](interfaces.md), on Windows only |
| EHLLAPI for DOS programs | No | |
| Host access classes: automation objects and C++ | Yes | Compile C++ programs again |
| SRPI | Different | The DLL is there, but it cannot send a request |
| APPC, CPI-C and LUA programs, APING | No | Lua scripts are a different function |
| STRPCCMD and PC Organizer for IBM i | No | |

## Files and printing

| Function | OpenPCOMM | Notes |
| --- | --- | --- |
| IND$FILE for TSO, CMS and CICS, with lists and templates | Yes | [Transfer files](transfer.md) |
| XMODEM, YMODEM and more for VT | Yes | [VT file transfer](transfer-vt.md) |
| Data transfer with IBM i | Yes | [Transfer data](transfer-data.md). It sends no Excel files |
| FTP client | Yes | OpenPCOMM also has TLS |
| FTP and file transfer from a command line | Different | Use a [script](scripts.md) |
| Import and export of office documents (IDP) | No | |
| Print screen, print collection, page setup | Yes | [Print](printing.md). It can make PDF files |
| Printer definition files | Yes | Only the source files (`.pdf`) |
| Host print transform | Yes | |
| PA1, PA2 and hold in a printer session | No | |
| ZipPrint | No | Use `File > Print Collection`, or a transfer |
| ODBC database access | No | |

## Connections and security

| Function | OpenPCOMM | Notes |
| --- | --- | --- |
| Telnet, TN3270E and TN5250 | Yes | |
| TLS with certificates | Yes | [Secure connections](security.md). It uses the certificates of the system |
| Printer session together with a display | Yes | |
| Load balancing, and a second server after an error (hot standby) | No | They need an IBM component and a Communications Server |
| IEEE 802.2, Enterprise Extender, AnyNet and DLUR | Yes | No test with a production host. Refer to [SNA](sna.md) |
| SDLC | Different | Only with the emulated line of an IBM 3705 |
| COM port, modem, X.25 and twinaxial | No | |
| IBM Communications Server client, Microsoft SNA client | No | Use Telnet to the server |
| IPX/SPX | No | |

## Setup and administration

| Function | OpenPCOMM | Notes |
| --- | --- | --- |
| Silent installation, components and upgrade | Yes | [Install details](install-details.md) |
| Policies | Yes | The names are [different](policies-details.md) |
| Environment variables in the paths of a profile | Yes | For keyboard, keypad, mouse and toolbar files |
| User preference manager | Different | The options are in the session manager and in the session |
| Detect and repair | Different | Start the setup program again |
| Trace | Yes | `Communication > Trace` writes a text file |
| Log viewer and information bundler | No | Use the trace, and remove private data first |
| Languages | Different | Seven languages for the menus, and a [list of code pages](languages.md) for hosts |

## Profiles

The manuals do not give the names of all keys in a profile. The program reads these
parts:

- The type of session, the host, the port, the LU or device names and the code page
- The screen size, automatic connection and TLS
- The keyboard file and the options for copy and paste
- The values of an SNA link, as [SNA details](sna-details.md#the-profile) tells

It keeps each line that it does not know, thus the profile stays correct for the old
program. If a profile has a connection that is not in OpenPCOMM, the program tells you
the reason and does not connect.

## Sources

- [Quick Beginnings, Version 13](https://www.ibm.com/docs/SSEQ5Y_13.0.0/com.ibm.pcomm.doc/books/pdf/quick_beginningsV130.pdf)
- [Emulator User's Reference](https://www.ibm.com/docs/en/SSEQ5Y_13.0.0/com.ibm.pcomm.doc/books/pdf/emulator_referenceV60.pdf)
- Version 5.7: [3270 reference](https://public.dhe.ibm.com/software/network/pcomm/publications/pcomm_57/pc3270ref.pdf),
  [5250 reference](https://public.dhe.ibm.com/software/network/pcomm/publications/pcomm_57/pc5250ref.pdf),
  [VT reference](https://public.dhe.ibm.com/software/network/pcomm/publications/pcomm_57/pcvtref.pdf) and
  [Administrator's Guide](https://public.dhe.ibm.com/software/network/pcomm/publications/pcomm_57/pcadmin.pdf)
