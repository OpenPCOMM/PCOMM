# Roadmap details

This document gives the tasks for each step of the [roadmap](roadmap.md).
A step is complete when its "Done when" check passes.
For code and tests from other projects, refer to
[Code and tests to use again](reuse.md).

## Rules for all steps

- Write the code in C++, and use MFC for the Windows program. Compile it
  with clang-retro.
- Write code from public standards and manuals. Refer to
  [Sources](#sources).
- Before you copy code from another project, read the
  [license condition](reuse.md#license-condition).
- Do not put IBM code, icons, messages, help text or code-page files in
  this repository. Draw new icons. Write new messages.
- Do not put tables or internal names from IBM programs in this
  repository.
- Keep the protocol code free of MFC and of Windows functions. Then the
  tests operate on Linux without a display.
- Add a byte-level test for each command, order and key. Get the expected
  bytes from a public manual.

## Design

| Library | Contents | Uses MFC |
| --- | --- | --- |
| `core` | Screens, data streams, code pages, Telnet, printer streams, file transfer protocols | No |
| `link` | TCP, UDP and serial connections | No |
| `sna` | The SNA node and its connections. Refer to [SNA details](sna-details.md) | No |
| `tls` | Secure connections and certificates. It puts TLS on a `Link` | No |
| `app` | Session windows, dialogs, printing, clipboard | Yes |
| `dos` | The full-screen program for DOS. Refer to [DOS details](dos-details.md) | No |
| `api` | EHLLAPI, PCSAPI, DDE and automation | Only for automation |

These base classes prevent duplicated code:

- `Screen` holds the cells, the cursor and the size. `ScreenImage`
  compares two pictures of a screen and finds the changed cells.
  `FieldScreen` adds fields, protection and insert mode. `Screen3270` and
  `Screen5250` inherit from `FieldScreen`. `ScreenVt` inherits from
  `Screen`.
- `Link` sends and receives bytes. Each connection type inherits from it.
- `Telnet` negotiates options. `Tn3270e`, `Tn5250e` and `TelnetVt`
  inherit from it.
- `Transfer` holds the progress, the time-out and the cancel function.
  Each file transfer protocol inherits from it.
- `PrintStream` changes host print data into pages. SCS, LU 3 and VT
  print data inherit from it.

## Windows targets

| Build | clang-retro configuration | Operates on |
| --- | --- | --- |
| 64-bit | `win7-x64` | Windows 7 and later |
| 32-bit | `win32-picolibc` or `win95-crtdll` | Windows 95 and later |

These facts about clang-retro control the build:

- A program for the `win10-x64` configuration does not start on an
  earlier Windows version. Thus, the 64-bit build uses `win7-x64`.
- The `win95` configuration needs `msvcrt.dll`. A new Windows 95
  installation does not have this file. Do not use this configuration.
- MFC is not in the clang-retro packages. Compile it from its source and
  keep the result in the CI cache.
- All clang-retro releases are nightly builds. Record the version that
  you use. Keep a copy of the toolchain with each OpenPCOMM release.
- On Windows 95, `CreateDCW`, `LoadStringW`, `wsprintfW`, `lstrcmpiW` and
  `lstrcpynW` have no function, but ANSI MFC programs import them. Find
  each call that the program makes and replace it. Ask the clang-retro
  project to correct MFC where that is better.
- The Windows targets are tested in Wine, not on Windows. Do a test on
  Windows 95 and on 64-bit Windows before version 0.1.

MFC supplies document and view classes, docking toolbars, printing,
property sheets, automation and sockets. Use these classes before you
write new ones.

## 1. Foundation

1. Add the license notice `SPDX-License-Identifier: AGPL-3.0-only` to
   each source file. Write the contributor agreement that the commercial
   license needs.
2. Add the CMake project and the clang-retro toolchain file.
3. Make the `core`, `link` and `app` libraries and an empty MFC window.
4. Add a test program for `core` that operates on Linux.
5. Add the CI for pull requests. It builds and tests only the changed
   libraries. It keeps packages and object files in a cache.
6. Add the CI for `main`. It builds and tests the full project for
   64-bit Windows 7 and for Windows 95.
   Refer to [Windows targets](#windows-targets).

Done when: CI makes an `.exe` file, and the window opens in Wine.

## 2. Telnet and text

1. `Link` over TCP with IPv4 and IPv6. Use non-blocking input and output.
2. Telnet options: BINARY, EOR, TERMINAL-TYPE, NEW-ENVIRON, ECHO and
   SUPPRESS-GO-AHEAD. Prevent option loops.
3. Keep-alive with NOP and TIMING-MARK. Automatic connection again after
   a failure.
4. Single-byte EBCDIC code pages with the euro versions. Make the tables
   from a public source with a clear license.
5. A trace of the sent and received data, with a viewer for the log.
6. A scripted host for the tests. It plays recorded bytes and compares
   the answers. Use the traces of x3270 as the first recordings.

Done when: the scripted host completes each negotiation, also when the
data arrives one byte at a time.

## 3. 3270 display

1. Commands: Write, Erase/Write, Erase/Write Alternate, Erase All
   Unprotected, Read Buffer, Read Modified, Read Modified All and Write
   Structured Field. Accept the SNA codes and the channel codes.
2. Orders: SF, SFE, SA, MF, SBA, IC, PT, RA, EUA and GE. MF must keep the
   attributes that it does not name.
3. Screens without fields. Read Modified must return their data.
4. Extended attributes: color, highlighting, background and character
   set. The reply modes field, extended field and character.
5. The APL and line-drawing character set for GE.
6. Structured fields: Read Partition, Query List, Set Reply Mode,
   Erase/Reset, Outbound 3270DS and the partition commands.
7. Models 2, 3, 4 and 5, and other sizes up to 16,383 positions.
8. Keyboard rules: protected and numeric fields, insert mode, Erase EOF,
   Erase Input, Dup, Field Mark, and the input inhibited states.
9. TN3270E with LU names, BIND-IMAGE, RESPONSES, SYSREQ, SCS-CTL-CODES
   and contention resolution. Go back to TN3270 when the host refuses
   TN3270E.

Done when: all of the 3270 tests pass, and ISPF panels are correct on a
Hercules test system.

## 4. Session window

1. The session frame with the menu, the toolbar, the status bar and the
   operator information area (OIA).
2. A GDI view that paints only the changed cells. Measure the paint time
   for a full 27 x 132 screen.
3. Automatic font size and fixed font size. Cursor types, rule lines and
   color mapping.
4. The connection dialogs, with separate session and link parameters.
5. Session profiles. Read the `.ws` files that users already have.
6. A session manager. It starts one session or a group of sessions, and
   it lets up to 52 sessions operate together.

Done when: a user can sign on, disconnect, save the profile and start it
again. This is version 0.1.

## 5. 5250 display

1. Commands: Clear Unit, Clear Unit Alternate, Clear Format Table, Write
   to Display, Write Error Code, Roll, Save Screen, Restore Screen and
   all of the read commands.
2. Parse each command by its length. A byte with the value X'04' in the
   data must not start a new command. For example, the address of row 4
   contains this byte.
3. Field format words: shift types, right adjust, mandatory enter,
   mandatory fill, auto enter, field exit required, monocase and dup
   enable.
4. Field control words: cursor progression, continued fields, word wrap,
   self-check digits, highlighted entry and transparent fields.
5. Keys: Field Exit, Field Plus, Field Minus, Dup, Help, Print, Roll,
   Attention, System Request, Test Request, Erase Input and insert mode.
6. Operator errors with the correct code, and the error line that comes
   back after Reset.
7. Screens of 24 x 80 and 27 x 132, and the IBM 5250 terminal types.
8. TN5250E with device names, automatic sign-on and printer devices.
9. The enhanced 5250 interface (ENPTUI): windows, selection fields, menu
   bars, scroll bars and programmable mouse buttons.

Done when: all of the 5250 tests pass, and sign-on, PDM and SEU screens
are correct on a public IBM i system.

The tasks are complete. The test on a public IBM i system is not done. For
the details, refer to [The 5250 display](5250.md).

## 6. VT display

Start with the VT code of D-Modem/gui. Then do the tasks that it does
not do. Tasks 1 to 9 are complete. [The VT display](vt.md) has the
details.

1. A parser for 7-bit and 8-bit controls. It keeps its state when a
   sequence or a UTF-8 character arrives in two parts.
2. VT52, VT100, VT220 and VT340 machine modes, with the correct
   identification answers.
3. Modes: origin, auto wrap, insert, new line, 80 and 132 columns,
   reverse screen, cursor visible, and the numeric and application
   keypads.
4. Tab stops, saved attributes, selective erase and protected characters.
5. Character sets G0 to G3, national sets, downloaded characters, ISO
   8859-15 and UTF-8.
6. The VT keyboard, user-defined keys, the compose key and the answerback
   message.
7. A history window with an adjustable size. Rows of 24, 36, 48, 72 and
   144.
8. Printing from the host: auto print, print controller and print screen.
9. Local editing: edit mode, guarded areas and block transmit.

Done when: the applicable `vttest` menus pass.

## 7. Security

1. TLS with a check of the host name and the certificate. Include
   connections that start TLS after the connection opens.
2. Client certificates from the Windows store and from smart cards.
3. A TLS library for Windows versions whose own TLS is too old.
4. Kerberos sign-on for 5250. No public document describes Kerberos for
   3270 Telnet.
5. Express logon for 3270, also in macros.
6. Keep passwords out of traces, profiles and macros.

Done when: connections to test hosts with a correct, an expired and an
incorrect certificate give the correct result.

The tasks are complete. Step 8 adds the macros, and they must follow
tasks 5 and 6. [Secure connections](security.md) has the details and the
tests that are not done.

## 8. Keyboard, edit and macros

1. A keyboard setup dialog and keyboard files for 3270, 5250, the
   combined layout and VT. Add the default layouts.
2. A popup keypad, a customized toolbar, mouse setup and hotspots.
3. Edit: select a block, cut, copy, copy append, paste, paste next, undo
   and clear. Control how a paste continues into the next fields.
4. Spreadsheet clipboard formats and Paste Link.
5. Record and play macros. Read the `.mac` files that users already have.
6. VBScript macros. Microsoft is removing VBScript from Windows, so
   also select a second script language.
7. Light pen functions with the mouse, and a response time monitor.

Done when: a recorded sign-on macro operates for each host type.

The tasks are complete. [Keyboard details](keyboard-details.md),
[edit details](edit-details.md), [macro details](macros-details.md),
[script details](scripts-details.md), [mouse details](mouse-details.md) and
[toolbar details](toolbar-details.md) have the files and the tests. A test on
real Windows and the use of Paste Link with Office are not done.

## 9. Printing

1. Print Screen with page setup, more than one screen on a page, and a
   print collection.
2. 3270 printer sessions: SCS (LU 1) and the 3270 data stream (LU 3),
   with the full set of SCS codes.
3. 5250 printer sessions. Use the SCS data, and also Host Print
   Transform.
4. An association between a display session and a printer session.
5. Printer definition files for direct output to a printer.
6. Print to a file and to PDF.

Done when: saved print jobs give the same pages as the approved examples.

The tasks are complete. [Print details](printing-details.md),
[host print details](host-printing-details.md) and
[printer definition details](printer-definition-details.md) have the files and
the tests. A test with a real mainframe, a real IBM i, real Windows and a real
printer is not done.

## 10. File transfer

1. IND$FILE for TSO, CMS and CICS, with structured fields and with the
   screen method. Include all of the allocation options.
2. Transfer types, translation tables, file lists, a time-out, and
   transfers in the background.
3. IBM i data transfer with SQL selection and the usual file types.
4. XMODEM, XMODEM-1K, YMODEM and YMODEM-G for VT sessions. Use the code
   of D-Modem/gui. It also gives ZMODEM and Kermit.
5. An FTP client with TLS.

Done when: text and binary files are the same after a transfer in both
directions. Measure the speed with a 10 MB file.

The tasks are complete. [Transfer details](transfer-details.md),
[data transfer details](transfer-data-details.md) and
[FTP details](transfer-ftp-details.md) have the protocols, the tests and the
speed. A test with a real mainframe, a real IBM i and real Windows is not done.
IND$FILE was tested with a host in the same program, and the data transfer with
Apache Derby.

## 11. Programming interfaces

1. EHLLAPI, with 32-bit and 64-bit DLLs. Programs made for the IBM
   interface must operate without changes.
2. PCSAPI to start, stop and query sessions.
3. The automation objects, for scripts and for Office.
4. The C++ host access classes.
5. DDE and SRPI.

Done when: the EHLLAPI examples in the public manual operate without
changes.

The tasks are complete, but SRPI cannot send a request, because the public
manuals do not describe its data. [The details](interfaces-details.md) have the
limits and the tests. A test with Office, with real Windows and with programs of
other companies is not done.

## 12. Graphics and languages

1. 3270 programmed symbols.
2. 3270 vector graphics for GDDM, with printing and a graphics cursor.
3. VT340 graphics: sixel and ReGIS.
4. Double-byte code pages for Japanese, Korean, and Simplified and
   Traditional Chinese, with the Windows input method.
5. Arabic and Hebrew, with right-to-left screens and Arabic shapes.
6. Translations of the program. Write new text for each language. Refer to
   [Translations](translations.md).

Done when: the graphics and language tests agree with the approved
pictures.

## 13. SNA connections

1. The SNA path control, LU 2, LU 1, LU 3 and LU 6.2 code in `sna`.
2. Enterprise Extender with HPR and a dependent LU requester (DLUR).
3. IEEE 802.2 on Ethernet, and AnyNet.
4. SDLC, X.25, asynchronous and twinaxial connections, where a user has
   the hardware.
5. The node status display and the configuration of the SNA node.

Done when: a 3270 and a 5250 session operate through a real SNA host for
each connection type. Do not say that a type operates until that test
passes.

The code for Ethernet, SDLC, Enterprise Extender and AnyNet is complete. The
test with a real host is not. A 3270 session operates with VTAM on an emulated
mainframe and an emulated SDLC line. All other tests use test hosts of this
project. X.25, SDLC on a serial port, asynchronous and twinaxial connections
wait for a user who has the hardware. [The details](sna-details.md#tests) have
the tests and the limits.

## 14. Setup and release

1. An installer with a silent mode, selected components and an upgrade
   that keeps the profiles.
2. Administrator policies that lock menus and settings.
3. New help text, with a page for each dialog.
4. Keyboard-only use, screen reader support and high-contrast colors.
5. Signed files and a list of the licenses. Include the license of MFC
   and libc++ (Apache-2.0 with the LLVM exception) and the notice of the
   mingw-w64 runtime.
6. A full comparison with the public IBM Personal Communications manuals.

Done when: a person who uses IBM Personal Communications can import the
profiles and do the same work. This is version 1.0.

The tasks are complete, but the files have no signature, because the project has
no signing account. [Make and sign a release](release.md) tells how to add one.
[The comparison](comparison.md) has the functions that are different. No test used
a real installation of IBM Personal Communications.

## Test systems

| Host type | Test system | Limit |
| --- | --- | --- |
| 3270 | Hercules with a public operating system | It does not have current z/OS functions |
| 3270 and 5250 | [go-ibmterm](https://github.com/D-Modem/go-ibmterm) and [D-Modem/bbs](https://github.com/D-Modem/bbs), on the same computer | They do not send all of the 5250 commands |
| 5250 | [PUB400](https://pub400.com/), a public IBM i system | Follow its rules of use |
| VT | A Linux system with [vttest](https://invisible-island.net/vttest/) | It does not test block mode fully. The tests in `core` use the examples of the VT330/VT340 manual |
| SNA | VTAM on Hercules with an emulated IBM 3705, for SDLC only | It has no Enterprise Extender, AnyNet, DLUR or 5250. These need a real host for the last check |

Tests in CI use only the scripted host and the go-ibmterm test programs.

## Sources

- IBM 3270 Data Stream Programmer's Reference, GA23-0059
- IBM 5250 Functions Reference Manual, SA21-9247
- [RFC 1576](https://www.rfc-editor.org/rfc/rfc1576.html), TN3270
- [RFC 2355](https://www.rfc-editor.org/rfc/rfc2355.html), TN3270E
- [RFC 1205](https://www.rfc-editor.org/rfc/rfc1205.html), 5250 Telnet
- [RFC 4777](https://www.rfc-editor.org/rfc/rfc4777.html), IBM i Telnet
- [VT220 Programmer Reference Manual](https://vt100.net/docs/vt220-rm/)
- [VT330/VT340 Programmer Reference Manual](https://vt100.net/docs/vt3xx-gp/)
- The public manuals of IBM Personal Communications and of
  [HCL Z and I Emulator for Windows](https://help.hcl-software.com/zie/ziewin/3.0/doc/admin/intro.html),
  for the list of features
- [clang-retro](https://clang-retro.github.io/) and its
  [MFC](https://github.com/clang-retro/mfc)
