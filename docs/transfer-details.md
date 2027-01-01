# Transfer details

This page is for developers. It tells how file transfer operates. The user page
is [Transfer files](transfer.md), and [Transfer files with a VT
session](transfer-vt.md). For IBM i, refer to
[Data transfer details](transfer-data-details.md).

## Parts

| Part | Function |
| --- | --- |
| `TransferFile` | The file on this computer. The owner of a transfer makes it. `LocalFile` in `app` is for Windows |
| `FileTransfer` | The base class of each protocol: the state, the number of bytes, the time-out and the stop function |
| `ScreenTransfer` | A transfer that uses the data stream of a 3270 display |
| `IndFileTransfer` | The program IND$FILE, with both of its methods |
| `IndFileOptions` | The options of the host command |
| `TransferText` | Changes the characters of a text file |
| `TransferSettings`, `TransferType`, `TransferList` | The settings in a profile, and the list files |
| `StreamTransfer` | A transfer that uses the line of a VT session and that can move many files |
| `ModemTransfer` in `modem` | XMODEM, YMODEM, ZMODEM and Kermit, with the code of D-Modem |
| `ZmodemDetector` | Finds the start of a ZMODEM transfer in the text of a host |
| `TransferJob` | The base class for the work of one command: the files and their states |
| `TransferQueue` | Transfers one file after the other |
| `TransferBatch` | Transfers all files with one `StreamTransfer` |
| `TransferController` in `app/src/transfers.cpp` | Does the commands of the menu |

No part waits. `Session::start_transfer()` gives a transfer to the session.
Then the data of the host starts each step. The window calls
`TransferJob::tick()` 10 times each second for the time-out and for the next
file. Thus each session transfers its files in the background.

While a transfer operates, `Session` refuses keys, text, paste and mouse input,
because they can destroy the data on the screen.

## The command

The session types the command at the cursor and presses Enter. If the host
type is CMS or CICS, it presses Clear first. Without Clear, it erases the field
from the cursor to its end first.

| Option | TSO | CMS | CICS |
| --- | --- | --- | --- |
| Text | `ASCII` | `ASCII` | `ASCII` |
| Binary | nothing | nothing | `BINARY` |
| Lines | `CRLF` | `CRLF` | `CRLF` |
| No lines | nothing | nothing | `NOCRLF` |
| Add to the file | `APPEND` | `APPEND` | `APPEND` |
| Record format | `RECFM(F)`, `(V)`, `(U)` | `RECFM F`, `V` | none |
| Record length | `LRECL(80)` | `LRECL 80` | none |
| Block size | `BLKSIZE(3120)` | none | none |
| Space | `SPACE(5,2) TRACKS`, `CYLINDERS`, or `AVBLOCK(400)` for blocks | none | none |

The options for a new file are only in a command that sends a file, and not
together with `APPEND`. CMS and CICS have `(` before the first option.

## The method with structured fields

The host uses this method if the terminal has the query reply Distributed Data
Management (`95`). This reply has the packet size. The host asks for it at the
start of each transfer.

The host sends requests in the structured field `D0`. The terminal answers with
the AID `88` and a field with the same type.

| Request | Code | Answer | Code |
| --- | --- | --- | --- |
| Open | `0012` | Opened | `0009` |
| Insert, then data | `4711`, `4704` | Inserted, with the record number | `4705` |
| Set cursor, then get | `4511`, `4611` | Data, with the record number | `4605` |
| Close | `4112` | Closed | `4109` |

An error answer has the first byte of the request, the byte `08` and a cause.
The cause `2200` is the end of the file. The cause `0100` stops the transfer.

After the file, the host opens a second file with the name `FT:MSG`. It has the
text of the result. `TRANS03` and `TRANS04` are good results.

If the host reads the screen with Read Modified after an answer, the terminal
sends the same answer again. Without a transfer, the terminal refuses the
requests, so that the host program ends.

## The method with the screen

The host uses this method if the terminal has no reply `95`. After
each write command that unlocks the keyboard, the program examines the last
position of the 24 x 80 screen. A screen of the transfer has a protected and
numeric attribute there. The first character is the type of the screen.

| Type | Function | Answer |
| --- | --- | --- |
| `C3` | The status: start, end or error, with a text | Enter |
| `C2` | The host asks for data | Enter, with the data on the screen |
| `C1` | The host sends data | Enter |
| `4C` | The host did not get the data | PF2. The transfer stops |

Each byte becomes one of 77 characters. Four tables have the 256 bytes, and a
special character selects the table. The class `CutCode` does this.

## Protocols for VT sessions

The library `modem` has XMODEM, XMODEM-1K, YMODEM, YMODEM-G, ZMODEM and Kermit.
The code of the protocols is that of D-Modem, in `third_party/dmodem-vt`. Each
transfer has a thread, which reads and writes the files. `ModemTransfer` moves
the data between the thread and the session.

- `SessionVt` gives the bytes of the host to the transfer and not to the screen. At
  the end, it shows the bytes that came after the transfer.
- `Connection` asks the session for more data only when the network accepted
  the last part. Thus the progress is correct, and `Stop` operates immediately.
- The thread calls a function when it has data. The window gets a message
  then, thus the transfer does not wait for the timer.
- Without the binary mode of Telnet, each CR of a file gets a NUL. Some hosts
  change CR LF to one byte.
- The name that a host gives has no function as a path. The program removes the folders,
  and it does not use a name of a device.

If `AskForZmodem` is `Y`, `SessionVt` examines the text of the host. The
first message of a ZMODEM program stops the screen, and the window asks the user.
If the user cancels, the host gets CAN characters, which stop its program.

The program for DOS and the web page do not have these protocols, because they
have no threads.

## Text

IND$FILE changes ASCII to EBCDIC with a fixed table. It does not know the code
page of the user. For this reason, `TransferText` does not send the real ASCII
code. It finds the EBCDIC code of a character in the host code page, and sends
the byte from which the fixed table makes this code. Then all characters of
the host code page are correct.

- A line that ends with LF gets CR LF.
- On Linux and macOS, the lines of a received file end with LF only. On
  Windows, they end with CR LF.
- A byte order mark at the start of a UTF-8 file does not go to the host.
- A character that the host does not have becomes a question mark.
- When the program receives text, it removes the end sign `1A`.
- `tools/make-pc-codepages.py` makes the tables of the PC code pages.

## Settings in the profile

The section is `[OpenPCOMM.Transfer]`. The file has only values that
are not the usual ones.

| Key | Value |
| --- | --- |
| `Host` | `TSO`, `CMS` or `CICS` |
| `Program` | The host program. The usual value is `IND$FILE` |
| `Place` | A partitioned data set for TSO, or a disk letter for CMS |
| `Folder` | The folder on this computer |
| `PacketSize` | 256 to 32767. The usual value is 16384 |
| `Timeout` | The time without an answer, in seconds. 0 is no limit. The usual value is 30 |
| `Pause` | The time between two files, in milliseconds. The usual value is 1000 |
| `Clear` | `Usual`, `Always` or `Never` |
| `LocalCodePage` | The code page of text files. 65001 is UTF-8 |
| `Translation` | Changes to the table, for example `20AC:9F 00A3:4A` |
| `Type1` to `Type32` | The name of a type, then its options with `;` between them |
| `Template1` to `Template32` | The local name, the host name and the type, with a vertical bar between them |

A list file has the section `[Transfer List]` and the keys `File1`, `File2` and
so on. They have the same form as a template.

## Measurements

`tools/host-files.py` is a host with IND$FILE. The measurements of January
2027 used it on the same computer, thus the network has no effect.

| Method | Send 10 MB | Receive 10 MB |
| --- | --- | --- |
| Structured fields, packet size 16384 | 0.12 s | 0.09 s |
| Screen | 3.0 s | 2.2 s |

With the screen, most of this time is in the test host, which is a Python
program. On a real network, the delay of the network has the largest effect. The
program sends one packet and waits for the answer. With a delay of 50 ms,
the calculated time for 10 MB is 31 s with the packet size 16384, and 15 s with
32767. The screen method needs more than 4 minutes.

The files were the same after each transfer: 10 MB of random bytes, and 20 000
lines of UTF-8 text.

`tools/host-telnet.py sh` was the host for the protocols of VT sessions, with the
programs `lrzsz` 0.12 and C-Kermit on the same computer. The files were the same
after each transfer. XMODEM adds bytes to the end of the last block.

| Protocol | File | Send | Receive |
| --- | --- | --- | --- |
| ZMODEM | 10 MB | 0.9 s | 0.2 s |
| YMODEM | 300 KB | 2.4 s | 3.1 s |
| YMODEM-G | 300 KB | not measured | 0.1 s |
| XMODEM-1K | 300 KB | 1.4 s | not measured |
| XMODEM | 300 KB | 3.9 s | 3.0 s |
| Kermit | 300 KB | 0.2 s | 1.2 s |

`rb` does not always answer the end of a YMODEM transfer. Then the program
waits 9 seconds more. The files are complete before this time.

## Compare with s3270

Traces of x3270 have transfers with TSO and CMS. The program gave the same
answers as s3270 for the structured fields of a 19 KB text file. In the
screen method, the program sends one character fewer on some screens, because it
never divides a byte between two screens.

## Not available

- The import and export functions for CICS, and IDP files.
- The host program IND$FILE for double-byte character sets. The usual one
  transfers [two-byte text](languages-details.md#file-transfer).
