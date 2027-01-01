# The VT display

This page gives the technical details of the parts for VT hosts: Linux,
UNIX and OpenVMS. The program does not have a VT session yet. Step 6 of
the [roadmap](roadmap.md) adds it.

## Classes

| Class | Function |
| --- | --- |
| `TelnetVt` | Terminal type (RFC 1091), window size (RFC 1073), echo, and the carriage return rule of RFC 854 |
| `VtKeyboard` | Changes keys and characters to the bytes for the host |
| `VtUserKeys` | The texts that the host loads in the function keys (DECUDK) |
| `VtCompose` | Makes one character from two |

The tests are in `telnet_vt_test.cpp` and `vt_keyboard_test.cpp`. The
expected bytes are from the
[VT220 Programmer Reference Manual](https://vt100.net/docs/vt220-rm/).

## Keys

A VT session will use these PC keys:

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

`vt_decode()` and `vt_encode()` know ASCII, the DEC Multinational set,
ISO 8859-1, ISO 8859-15 and UTF-8. If the host cannot get a character, the
program sends nothing for it.

## Cells

A cell can have a color from the host, bold and italic. Each row has a
size: normal, double width, or one half of a double height. In a row with
double width, only the first half of the cells shows.
