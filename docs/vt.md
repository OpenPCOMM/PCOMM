# The VT display

This page gives the technical details of the parts for VT hosts: Linux,
UNIX and OpenVMS. Only the Windows program has a VT session at this time.
Local editing, block transmit and printing from the host are not complete.

## Classes

| Class | Function |
| --- | --- |
| `SessionVt` | Connects Telnet, the keyboard and the screen |
| `ScreenVt` | The screen, the old rows and the answers to the host. It contains the VT code of D-Modem |
| `VtMachine` | The list of the terminals |
| `TelnetVt` | Terminal type (RFC 1091), window size (RFC 1073), echo, and the carriage return rule of RFC 854 |
| `VtKeyboard` | Changes keys and characters to the bytes for the host |
| `VtCompose` | Makes one character from two |

`vt_engine.h` gives the functions that the public header of the VT code
does not have. Only these files use `third_party/dmodem-vt`. Do not change
the files there. Refer to its
[README](../third_party/dmodem-vt/README.md).

The tests are in `session_vt_test.cpp`, `telnet_vt_test.cpp` and
`vt_keyboard_test.cpp`. The expected bytes are from the
[VT220 Programmer Reference Manual](https://vt100.net/docs/vt220-rm/).

## Terminals

The Telnet terminal type is the name of the terminal.

| Name | Terminal |
| --- | --- |
| `VT52`, `VT100`, `VT102` | The first DEC terminals |
| `VT220`, `VT320`, `VT340` | 8-bit controls, national sets, downloaded characters and user-defined keys. `VT220` is the default |
| `VT420`, `VT525` | Left and right margins and rectangular areas. `VT525` also has colors |
| `xterm` | The colors, the mouse codes and the window title of xterm |
| `ANSI` | A PC terminal with code page 437. It can use the VGA bitmap font |

A command that the selected terminal does not know has no effect. For
example, a VT220 ignores colors.

## Settings

These keys are in the section `OpenPCOMM` of the profile:

| Key | Value |
| --- | --- |
| `VTMachine` | A name from the table of terminals |
| `VTCharacterSet` | `UTF-8` (the default), `ASCII`, `DEC`, `ISO8859-1` or `ISO8859-15` |
| `VTHistory` | The number of old rows, from 0 to 100000. The default is 1000 |
| `VTAnswerback` | The answer to ENQ, with a maximum of 30 characters. The host can read it. Do not write a password in it |
| `VTBackspaceDelete` | `N` sends BS and not DEL for the Backspace key |
| `VTBitmapFont` | `Y` uses the bitmap font of the `ANSI` terminal |

The host can change the size of the screen, for example with the command
for 132 columns. The window then shows the new size.

## Old rows

Rows that go off the top of the screen go into the history. The bottom row
of the window shows `History` and the number of rows that you went back.
The next key goes back to the screen of the host. When the host writes more
rows, the rows that you read stay at their position.

The mouse wheel moves three rows. If the host asked for mouse codes, the
session sends the mouse buttons and the wheel to the host. It does not send
mouse movement.

## Keys

A VT session uses these PC keys:

| Key | Function |
| --- | --- |
| F1 to F4 | PF1 to PF4 |
| F5 to F12 | F5 to F12 |
| Ctrl+F1 to Ctrl+F10 | F11 to F20 |
| Shift+F6 to Shift+F12 | The text of the host for F6 to F12 |
| Ctrl+Shift+F1 to Ctrl+Shift+F10 | The text of the host for F11 to F20 |
| Home, End | Find, Select |
| Insert, Delete | Insert Here, Remove |
| Page Up, Page Down | Previous Screen, Next Screen |
| Keypad 0 to 9, `.`, `-`, Enter | The same keys of the VT keypad |
| Keypad + | The comma of the VT keypad |
| Pause | Hold Screen |
| Ctrl+Break | Break |
| Alt+F1 | Compose |
| Alt+F2 | Answerback |

F15 is the Help key and F16 is the Do key. F1 to F5 of a VT220 are
functions of the terminal and send nothing.

Two codes are different from a VT220:

- At the VT200 level, Shift+Tab sends `CSI Z`. A VT220 sends HT, but
  programs of today use the code of later terminals.
- You can set Backspace to send BS. The default is DEL.

## User-defined keys

The texts of all keys have 256 bytes together. An error in the data stops
the load, and the keys before the error keep their new texts. After a load
that locks the keys, only the user can unlock them.

## Characters

The VT code gets UTF-8 when the session uses ISO 8859-1 or ISO 8859-15,
because it does not know these sets. The host can change between UTF-8 and
the DEC sets with `ESC % G` and `ESC % @`.

`vt_decode()` and `vt_encode()` know ASCII, the DEC Multinational set,
ISO 8859-1, ISO 8859-15 and UTF-8. If the host cannot get a character, the
program sends nothing for it.

## Cells

A cell can have a color from the host, bold and italic. Each row has a
size: normal, double width, or one half of a double height. In a row with
double width, only the first half of the cells shows.

A cell can have a bitmap. The bitmap comes from a character that the host
loaded (DECDLD) or from the font of the `ANSI` terminal. The view stretches
it to the size of the cell. A character from East Asia uses two cells.

## Results of vttest

`tools/compare-xterm.py` runs `vttest` 2.7 (20261208) in a `VT220` and a
`VT420` session and in xterm 390. Refer to
[Tests and measurements](testing.md#compare-with-xterm). Menus 1 to 4, 6, 8,
10 and 11.1 to 11.4 show the same screens as xterm, with these exceptions:

| Difference | Cause |
| --- | --- |
| Device attributes | Each program gives its own list of functions |
| 3.10 and the locking shifts of menu 11, with UTF-8 | `vttest` sends 8-bit characters that are not correct UTF-8. This program shows the replacement character |
| 7, the VT52 graphics characters | This program uses the DEC Special Graphics set for the VT52 mode, as the VT100 manual permits. xterm uses the set of the real VT52 |
| DECRQM | This program reports 0 for modes that it does not know |
| DECREQTPARM and DECRQUPSS | The answers have different start values. xterm does not answer DECREQTPARM for a VT220 |
| DECTABSR | This program also reports the tab stop in column 1 |
| DECCIR after the last column | The reports have different values for the wrap flag |
| DECRQSS of the status line and of DECSACE | xterm does not have a status line. The start value of DECSACE is different |
| DECRQCRA of the full screen | xterm does not include the cells that no program used |
| Reports of macro space, memory, data integrity and multiple sessions | This program does not have these functions, and it sends no answer |
| The tests of the status line | xterm writes the text in the usual screen. This program keeps it away from the screen, but the window does not show it |
| SL, SR, SPA, EPA and REP in menu 11.7 | They are not functions of the DEC terminals |

Menu 5 (the keyboard) and menu 9 (known errors) need a person. Byte-level
tests examine the keyboard.
