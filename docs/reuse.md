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
| 1. Foundation | The CMake toolchain file of D-Modem/gui | Add a Windows x64 target |
| 2. Telnet and text | The design of `dmc_vt`: bytes go in, and cells and answers come out | Make `Screen` and `Telnet` the same way |
| 3. 3270 display | x3270 `ctlr.c`, `sf.c` and `telnet.c` | Compare the results. Use the code if the license permits it |
| 4. Session window | D-Modem/gui `termview.cpp` | Use its painting method in an MFC view |
| 5. 5250 display | tn5250 `session.c`, `wtd.c` and `field.c` | Compare the results |
| 6. VT display | D-Modem/gui `core/src/vt*.c` | Put `ScreenVt` around it |
| 7. Security | The TLS and proxy code of x3270 | Compare the design |
| 9. Printing | x3270 `pr3287` and tn5250 `lp5250d` | Compare the SCS codes |
| 10. File transfer | x3270 `ft_cut.c` and `ft_dft.c` for IND$FILE. D-Modem/gui `core/src/xfer*.c` for XMODEM, YMODEM, ZMODEM and Kermit | Put `Transfer` around it |
| 12. Graphics and languages | D-Modem/gui `vt_gfx.c` and `vt_regis.c` for sixel and ReGIS. The double-byte code of x3270 | Put the base classes around it |

## VT code from D-Modem/gui

The VT code is the largest part that this project can use without a
rewrite:

- It is C with no drawing code and no Windows functions.
- It compiles without changes for Windows 10 x64 and with the
  clang-retro configuration for Windows 95.
- 13 checks of cursor, wrap, tab, character set, VT52 and erase functions
  pass on Linux. They also pass in Wine for the two Windows targets.

Do these tasks before you use it:

- Select the Latin-1 character set for hosts that send 8-bit controls.
  The UTF-8 default does not accept them.
- Add local editing and block transmit. A search did not find them.
- Run `vttest`. That project has no `vttest` results.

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

Step 1 of the roadmap selects the license. The selection controls what
you can copy:

- With AGPL-3.0, you can use code from each project in the table. Keep
  all of the copyright notices.
- With a permissive license, you can copy the x3270 code. You cannot copy
  the other code without permission from its owners.

Programs from other companies load the DLLs of step 11. If the license is
AGPL-3.0, add an exception for these DLLs.
