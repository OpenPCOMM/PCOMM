# Tests and measurements

Refer to [Build and test](building.md) to build the programs.

| Program | Purpose |
| --- | --- |
| `core/core_tests` | Byte-level tests of the protocols, the screens and the code pages |
| `link/link_tests` | Tests of the TCP link and of the reconnect function |
| `core/replay` | Gives recorded host bytes to a session and writes the screen |
| `core/bench` | Measures the time for one screen update |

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
