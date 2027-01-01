# Code and tests to use again

This document compares other terminal emulators with the
[roadmap](roadmap-details.md). It tells you which code and tests to use
in each step. The comparison is from January 2027.

## Comparison

| Project | Language | License | 3270 | 5250 | VT |
| --- | --- | --- | --- | --- | --- |
| [D-Modem/gui](https://github.com/D-Modem/gui) | C, C++ | AGPL-3.0 or commercial | No | No | VT52 to VT525 |
| [x3270](https://github.com/pmattes/x3270) | C | BSD, 3 clauses | Yes | No | Basic |
| [lib3270](https://github.com/PerryWerneck/lib3270) | C | LGPL-3.0 or later | Yes | No | Basic |
| [tn5250](https://github.com/tn5250/tn5250) | C | LGPL-2.1 or later | No | Yes | No |
| [tn5250j](https://github.com/tn5250j/tn5250j) | Java | GPL-2.0 or later | No | Yes | No |

No project in this table gives all three displays. The table does not
include a project with 3270 vector graphics, SNA connections or the full
programming interfaces. Write that code in this project.

## Code for each step

| Step | Use | How |
| --- | --- | --- |
| 1. Foundation | The CMake toolchain file of D-Modem/gui | Add the 64-bit target `win7-x64` |
| 2. Telnet and text | The design of `dmc_vt`: bytes go in, and cells and answers come out | Make `Screen` and `Telnet` the same way |
| 3. 3270 display | x3270 `ctlr.c`, `sf.c` and `telnet.c` | Use the code, or compare the results |
| 4. Session window | D-Modem/gui `termview.cpp` | Use its painting method in an MFC view |
| 5. 5250 display | The tn5250 program | Compare the results. Do not copy the code |
| 6. VT display | D-Modem/gui `core/src/vt*.c` | Put `ScreenVt` around it |
| 7. Security | mbedTLS, and the TLS code of x3270 | Use mbedTLS as a library. Compare the design of x3270 |
| 9. Printing | x3270 `pr3287` and tn5250 `lp5250d` | The code is new and comes from public manuals. Compare the results with these programs |
| 10. File transfer | x3270 `ft_cut.c` and `ft_dft.c` for IND$FILE. D-Modem/gui `core/src/xfer*.c` for XMODEM, YMODEM, ZMODEM and Kermit | Put `ModemTransfer` around it. The data transfer with IBM i is new code from the public specification of DRDA. The FTP client is new code from RFC 959, 1123, 2428, 3659 and 4217 |
| 12. Graphics and languages | D-Modem/gui `vt_gfx.c` and `vt_regis.c` for sixel and ReGIS. The double-byte tables of x3270, and the Arabic and Hebrew code pages of ICU | Put the base classes around it |

## VT code from D-Modem/gui

The VT code is the largest part that this project can use without a
rewrite:

- It is C with no drawing code and no Windows functions.
- It compiles without changes for Windows 10 x64 and with the
  clang-retro configuration for Windows 95.
- 13 checks of cursor, wrap, tab, character set, VT52 and erase functions
  pass on Linux. They also pass in Wine for the two Windows targets.

Step 6 uses this code. It is in `third_party/dmodem-vt`. To correct it,
change D-Modem/gui first, then copy the files again with
`tools/update-dmodem-vt.sh`. [The VT display](vt.md) gives the results of
`vttest`.

## Test hosts

| Host | Use it for | License effect |
| --- | --- | --- |
| [go-ibmterm](https://github.com/D-Modem/go-ibmterm) `gfxtest` | 3270 screens, query replies, programmed symbols and vector graphics | None. It is a different program |
| go-ibmterm `tn5250test` | 5250 fields, colors and keys | None |
| [D-Modem/bbs](https://github.com/D-Modem/bbs) | Full 3270 and 5250 sessions with sign-on, menus and IND$FILE | None |
| [D-Modem/login](https://github.com/D-Modem/login) | Full-screen VT menus. It has no 3270 or 5250 server | None |
| x3270 `.trc` files and `playback` | Recorded 3270 data streams | BSD. Keep the notice |

The go-ibmterm 5250 host does not send Write Error Code, Save Screen or
Restore Screen, and it has no printer sessions. Use PUB400 for these
functions.

Some x3270 traces contain screens from commercial hosts. Do not copy
those traces into this repository.

Use two clients on each test host: this program and `s3270` or `tn5250`.
If the two clients show different screens, find the cause before you
continue.

## License condition

The license of this project is AGPL-3.0-only, with a
[commercial license](../COMMERCIAL.md) as an alternative. All code in the
program must be permitted under both licenses.

| Code | Can you copy it? | Condition |
| --- | --- | --- |
| D-Modem | Yes | The same person owns D-Modem and OpenPCOMM, and permits all D-Modem code under the two licenses. This does not include the parts of other projects in D-Modem |
| Fonts in D-Modem/gui `vt_data.c` | Yes | They stay LGPL-2.0 or later. Give their license text and their source with each program. A person with the commercial license must also be able to replace them |
| x3270 | Yes | Keep the copyright notices |
| ICU, code page tables | Yes | Keep the notice of Unicode |
| lib3270, tn5250 and tn5250j | No | Their licenses do not permit a commercial license from this project |

The SNA code is new, from the public manuals in [SNA details](sna-details.md#sources).

For the code that you cannot copy, run the program and compare the
results. Write new code from the public manuals.

Programs from other companies load the DLLs of step 11. An
[additional permission](../INTERFACE-EXCEPTION.md) lets these programs keep
their own licenses. Do not link code into these DLLs that does not permit
this.
