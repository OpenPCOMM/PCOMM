# Move from IBM Personal Communications

OpenPCOMM does the daily work of IBM Personal Communications: 3270, 5250 and VT
sessions, printers, file transfer, macros, and programs that control a session.
This page tells you how to move, and what is different.

**No test used a real installation of IBM Personal Communications or a
production host.** Keep your old program until your own work is correct with OpenPCOMM.

## Move your files

1. [Install OpenPCOMM](install.md). The two programs can be on one computer.
2. Copy your files into one folder.
3. Start the session manager, and select this folder.
4. Open a session, and do your usual work with it.

| Your files | Result |
| --- | --- |
| Session profiles (`.ws`) | They open. Lines that OpenPCOMM does not know stay in the file |
| Macros and VBScript macros (`.mac`) | They play |
| Keyboard files (`.kmp`) | They operate |
| Batch files (`.bch`) | They start the sessions |
| Printer definition files (`.pdf`) | They operate. Files with the extension `.pdt` do not |
| Toolbar, keypad, mouse and translation files | Make them again in OpenPCOMM |
| Colors, fonts and window places | Select them again, then save the profile |
| SNA configurations (`.acg`) | Type the values in the `Link Parameters` |
| Data transfer requests (`.tto`, `.tfr`) | Make them again in `Transfer` |

## Know the differences

These functions do not exist in OpenPCOMM:

- SDLC cards, modem and X.25 connections
- Connections through an IBM Communications Server client
- A session in a document of a different program (OLE)
- SNA programs of your own (APPC and CPI-C)
- Access to ODBC databases, and ZipPrint

OpenPCOMM adds functions: full Unicode text, PDF files from the screen and from
host printers, Lua scripts, VT340 graphics, TLS for file transfer, and programs
for macOS, Linux, DOS and the web.

[Comparison details](comparison-details.md) has each function.

## Tell us

If your work needs a function that is not here, or if a profile does not open,
[tell us](https://github.com/OpenPCOMM/PCOMM/issues). Remove private host data first.
