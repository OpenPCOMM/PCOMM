# Tests and measurements

Refer to [Build and test](building.md) to build the programs.

| Program | Purpose |
| --- | --- |
| `core/core_tests` | Byte-level tests of the protocols, the screens and the code pages |
| `link/link_tests` | Tests of the TCP link and of the reconnect function |
| `tls/tls_tests` | Tests of secure connections, with a TLS host in the same program. Refer to [Secure connections](security.md#tests) |
| `tls/tls_bench` | Measures the start of TLS and the speed of the data |
| `api/api_tests` | Tests of the programming interfaces for other programs. Refer to [their details](interfaces-details.md#tests) |
| `api/api_bench` | Measures the requests of other programs |
| `script/script_tests` | Tests of the script objects with Lua. Refer to [Script details](scripts-details.md#tests) |
| `modem/modem_tests` | Tests of XMODEM, YMODEM, ZMODEM and Kermit: two transfers that operate together, through Telnet |
| `sql/sql_tests` | Tests of the data transfer with IBM i. Refer to [Data transfer details](transfer-data-details.md#tests) |
| `ftp/ftp_tests` | Tests of the FTP client with a host in the same program. Refer to [FTP details](transfer-ftp-details.md#tests) |
| `sna/sna_tests` | Tests of the SNA node and its connections, with a host in the same program. Refer to [SNA details](sna-details.md#tests) |
| `dos/dos_tests` | Tests of the DOS program without hardware. Refer to [DOS details](dos-details.md#tests) |
| `core/replay` | Gives recorded host bytes to a session and writes the screen |
| `core/vectors5250` | Compares this project with a recorded IBM controller. Refer to [Compare with Solstice](#compare-with-solstice) |
| `core/bench` | Measures the time for one screen update, and the time to translate a message |
| `openpcomm /check-dialogs FILE` | Writes each text that does not fit in its dialog, in each language. Refer to [Translations](translations.md#check-the-texts) |

## Host scripts

`core/tests/data/hosts` has one file for each negotiation. The test plays
each script two times. The second time, the session gets one byte in each
call. The answers must be the same.

A line has a command and its data. `#` starts a comment.

| Command | Function |
| --- | --- |
| `host BYTES` | Give bytes to the session |
| `reply BYTES` | Compare all of the bytes that the session sent after the last `reply` |
| `key NAME` | Press a key, for example `Enter` |
| `type TEXT` | Type characters |
| `screen ROW COLUMN TEXT` | Compare the characters on the screen |
| `mode`, `inhibit`, `size`, `lu-name` | Compare the state of the session |
| `lu NAME...`, `model NUMBER` | Set the options of the session. Put them first |

The notation for bytes has these parts, with spaces between them:

| Part | Example |
| --- | --- |
| Hexadecimal byte | `f5 c3` |
| Telnet name | `IAC DO TN3270E` |
| ASCII text | `'IBM-3278-2-E'` |
| EBCDIC text, code page 037 | `"READY"` |

At the end of the script, each byte that the session sent must be in a
`reply`.

### Scripts for 5250

Put `type-5250 MODEL` first, for example `type-5250 3477-FC`. The command
`record` adds the 5250 header and the Telnet bytes, so that a script has
only the operation code and the data of the manual.

| Command | Function |
| --- | --- |
| `device NAME...` | Set the device names |
| `user NAME PASSWORD DES` or `SHA` | Set the automatic sign-on |
| `seed HEX` | Set the random number of the terminal |
| `negotiate` | Do the usual start of a connection |
| `record OPCODE BYTES` | Give a record to the session |
| `answer BYTES` | Compare the data of the record that the session sent |
| `error NUMBER` | Compare the number of the operator error |

To see the screens of a script in the program, start this host. Then
connect a 5250 session to `localhost`, port 2324. The host sends the next
record after each answer.

    tools/host5250.py core/tests/data/hosts/tn5250-controls.txt

### Scripts for printers

Put `printer` first for a 3270 printer. `display NAME` asks for the printer of
a display session. For a 5250 printer, put `printer-5250` first. A model after
it selects Host Print Transform.

| Command | Function |
| --- | --- |
| `job TEXT` | Compare the lines of the next print job, with `/` between them. Without a text, there must be no job |
| `wait SECONDS` | Let time go by |

## Saved print jobs

The directory `core/tests/data/jobs` has print jobs of hosts with their
approved pages. `core/tests/print_job_test.cpp` prints them and compares each
page. The unit is 1/1440 inch.

| Line | Function |
| --- | --- |
| `set KEY=VALUE` | A key of the section `[printers]` of a profile |
| `codepage NUMBER` | The host code page. The usual one is 37 |
| `scs BYTES`, `lu3 BYTES` | A record with SCS data, or with a 3270 command |
| `scs5250 BYTES` | SCS data for a 5250 printer |
| `end` | The end of a job |
| `job` | The approved result: a job starts |
| `page WIDTH HEIGHT` | A page |
| `run X Y PITCH HEIGHT STYLE` and the text after a vertical bar | Characters at a place |
| `raw BYTES` | Data for the printer, without pages |

If you change the result of a job, compare the new pages with the manual before
you approve them.

To print these jobs in the program, start this host. Then connect a 3270
printer session to `localhost`, port 3287. With `--tn3270`, the host does not
use TN3270E. With `--tn5250`, the host is for a 5250 printer session.

    tools/host-printer.py core/tests/data/jobs/report.txt
    tools/host-printer.py --tn5250 core/tests/data/jobs/5250-setup.txt

## File transfer

`core/tests/transfer_host.cpp` is a host with IND$FILE for the tests. To
transfer files with the program, start this host and connect a 3270 session to
`localhost`, port 3289. The host keeps the files in the folder. With `--screen`,
it uses the method with the screen. With `--delay 0.1`, it is slow.

    tools/host-files.py /tmp/host-files

Type `LIST` on the host screen to see the files.

## Damaged data

A host can send wrong data. The test `damaged_records_5250` changes random
bytes in the records of the scripts and gives them to the terminal. The
preset `linux-asan` stops if the terminal uses wrong memory. A longer run
of January 2027 used more than 900 000 records. The test
`damaged_print_jobs_are_safe` does the same with the saved print jobs.

## Replay

`core/replay` reads from its standard input:

- `--input bytes`, the usual mode, reads all bytes from the host. Then it
  writes the state one time.
- `--input steps` reads the lines `host HEX`, `key NAME` and `type TEXT`.
  It writes the state after each line.

The state is the size, the cursor, the bytes for the host and the rows.
`--display 5250` selects a 5250 display. `--model 2` is 24x80 and
`--model 5` is 27x132. `--display vt --machine VT420` selects a VT display.

## Compare with s3270

`tools/compare-s3270.py` gives the host bytes of x3270 trace files to
`replay` and to s3270. It compares the characters and the cursor after
each record.

    tools/compare-s3270.py build/linux/core/replay ~/x3270/s3270/Test/*.trc

Do not copy trace files into this repository. They can contain the data
of a company.

The comparison of January 2027 used s3270 4.1 and the 3270 traces of
x3270 that have single-byte characters. 45 traces gave the same screens.
These are the causes of the other differences:

| Difference | Cause |
| --- | --- |
| Contention resolution | s3270 4.1 does not accept this function |
| Text mode in TN3270E | s3270 4.1 loses each second character |
| Repeat to Address without its data | s3270 4.1 uses bytes after the end of the record |
| A field with the APL character set | The text output of s3270 does not use the set. The x3270 window does, as this project does |
| A no-break space | This project shows a space |

## Compare with tn5250

`tools/compare-tn5250.py` gives the records and the keys of the 5250 host
scripts to `replay` and to the program tn5250. It compares the characters,
the cursor and the data for the host after each step. It needs the Python
package `pyte`.

    tools/compare-tn5250.py build/linux/core/replay tn5250 core/tests/data/hosts/tn5250-*.txt

The comparison of January 2027 used these scripts and eight scripts with
random screens and keys, approximately 500 steps in total. It found one
error in this project: Field Exit did not fill a position that the user
skipped. These are the causes of the other differences:

| Difference | Cause |
| --- | --- |
| The operation code of an answer | tn5250 sends X'03'. RFC 1205 shows X'00' |
| Operator errors | tn5250 sends the error to the host immediately. This project shows it, and sends it only if the user presses Help |
| Enter in a right-adjust field | tn5250 sends the data. The manual needs Field Exit first |
| Insert mode after Reset | tn5250 stays in insert mode |
| Roll | tn5250 moves the area one row too low |
| Windows | The text version of tn5250 stops when it gets a window |

## Compare with Solstice

[Solstice](https://github.com/solstice-project/solstice) is an emulator of
the AS/400. Its directory `docs/5250-vectors` has 203 recorded sessions of
an IBM 2661 workstation controller, which operates with the program of IBM.
Each step has the cursor, the rows and the data for the host.
`vectors5250` plays the sessions and compares each step. The file
`docs/5250-display-session.md` of Solstice explains the sessions.

    git clone https://github.com/solstice-project/solstice ~/solstice
    build/linux/core/vectors5250 ~/solstice/docs/5250-vectors/*.vec

The comparison of January 2027 used commit `41da1af`. 120 of the 203
sessions are the same in all steps. Before the corrections, 96 were the
same. The comparison found these errors in this project, which are now correct:

- A code below X'40' that is not an order stopped the record. The host
  lost the remaining part of the screen.
- The cursor left a full signed or right-adjust field automatically. Thus,
  the user could not select the sign, and the next character went to the
  next field.
- Read Input Fields sent the fields when the user changed nothing.
- The data of a transparent field did not have its address.
- Help, Print, Clear and Home did not check the field of the cursor.
- Field Minus did not operate in an empty number field.
- A header that is too short for the function keys changed some of them.
- A host could not stop the keys that wait for it.
- Small errors of Insert, Back Tab, Cursor Select and the error numbers.

The 2661 is older than the 5494, which is the model for this project.
These are the causes of the other differences:

| Difference | Cause |
| --- | --- |
| Query reply | It describes a different controller |
| A write or a read during an operator error, or in the system request line | The 2661 refuses it with X'082D0100'. This project does it, because its error line is not a part of the screen |
| A field that starts in a different field, or before the last one | The 2661 refuses it. This project accepts it, so that the screen is not lost |
| A Read command after a later record | The 2661 forgets it. Here, it stays, as the 5494 manual tells for the commands that read the screen |
| The cursor while the keyboard is locked | The 2661 moves it immediately. This project moves it when the host unlocks the keyboard |
| Attention while the host works | The 2661 keeps the key. This project sends it immediately, to stop a program |
| Backspace | On the 2661, it only moves the cursor. Here, it also removes the character, as on a PC |
| Keys that are not correct in the system request line | The 2661 shows the error 0006. This project ignores them |
| Row 1, column 1 after Clear Unit | The 2661 puts an attribute there. The screen looks the same |
| The Hex key and the fast cursor keys | This project does not have them |
| The codes of some negative responses | The 2661 finds a different error first |
| The cursor and the keyboard after refused data | The 2661 locks the keyboard or moves the cursor. Here, they stay |
| The error line after Help, or after a second error from the host | The 2661 changes only a part of the line |

A temporary version that operated as the 2661 for the first rows of this
table had 152 equal sessions. These causes explain the first difference in
each of the others.

## Compare with xterm

`tools/compare-xterm.py` runs the program
[vttest](https://invisible-island.net/vttest/). It gives the bytes of
vttest to `replay` and to xterm, and compares the characters, the cursor
and the answers at each screen. It needs an X display.

    Xvfb :9 &
    DISPLAY=:9 tools/compare-xterm.py --machine VT220 build/linux/core/replay vttest 1 2 11.1

The results are in [The VT display](vt.md#results-of-vttest).

To use the window with a real program, start this host. Then connect a VT
session to `127.0.0.1`, port 2323.

    tools/host-telnet.py vttest

## Compare with Hercules

[Hercules](https://github.com/SDL-Hercules-390/hyperion) is an emulator of
IBM mainframes. Its file `console.c` is the host side of TN3270. The
license of Hercules is the Q Public License. Do not copy its code.

`tools/test-hercules.py` starts Hercules without an operating system for
each test, and connects a session to it. The test puts a small channel program into the
storage of Hercules. Then it compares the screen of the session and the
data that Hercules received.

    tools/test-hercules.py build/linux/core/replay hercules

If Hercules is not installed, give the directory of its device modules with
`--modules`. The ten tests passed with Hercules 4.9.1 in January 2027. They
do not replace a test with an operating system.

The scripts `hercules-3270.txt` and `hercules-refused.txt` send the same
sequence of commands as Hercules, with data that we wrote.

| Function of Hercules | Result |
| --- | --- |
| It sends the first screen and does not wait for the answers to the options | Correct |
| It has no TN3270E | Correct. The session uses TN3270 |
| It asks for a different terminal type if it does not know the first one | All types that this project sends are in its list |
| An LU name is a device number or a group name, for example `0C0` | Correct |
| It sends Read Buffer and Read Modified without a key, and waits for the data | Correct, but Read Buffer after SysReq gave incorrect data. This is corrected |
| It restores a screen with the data of Read Buffer | Correct in the three reply modes |
| The 3215 and 1052 consoles read lines that end with CR LF. CR NUL removes the line | A VT session lost each line. This is corrected |

These limits of Hercules have an effect on a session:

- It does not see that a session stopped while its device has an interrupt
  that the operating system did not read. Until then, it refuses a new
  session for the same device.
- It reads a group name with a maximum of four hexadecimal digits, for
  example `FACE`, as a device number.
- It stops the connection when it refuses an LU name. It does not ask for
  the next name in the list.
- It accepts only the printer type `IBM-3287-1`.
- It sends Write Structured Field only to a terminal type that ends with
  `-E`, or to `IBM-DYNAMIC`.

## Measurements

`core/bench` makes its own screens. These times are from a Linux
computer with one 27x132 screen of 297 fields:

| Work | Time |
| --- | --- |
| Write all cells | 18 µs |
| Find the changed cells | 114 µs |
| Make the reply of the Enter key | 11 µs |

To find the changed cells, `ScreenImage` compares the new picture with
the last one. The comparison is simple, and its time is small. A list of
changed areas in each order of the data stream is not necessary.

A 5250 screen with 9 input fields in each of its 27 rows has these times:

| Work | Time |
| --- | --- |
| Write all cells | 40 µs |
| Make the picture | 11 µs |
| Make the reply of the Enter key | 40 µs |
| Tab | 1 µs |

A VT screen of 24x80 has these times for 64 KB of data from the host:

| Work | Time |
| --- | --- |
| Lines of text that roll the screen | 1.5 ms |
| Lines of text in UTF-8 | 1.1 ms |
| Colors and cursor positions | 0.8 ms |
| Make the picture | 26 µs |
| Find the changed cells | 36 µs |

No part is slow when you compare it with the paint time of the window.
