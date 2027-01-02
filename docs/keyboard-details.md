# Keyboard details

## Parts

| Part | Contents |
| --- | --- |
| `core/include/openpcomm/action.h` | The list of all functions, their names in files, and texts and macros |
| `core/include/openpcomm/keyboard_map.h` | The numbers of the keys, the layouts and the keyboard files |
| `app/src/keyboard_dialogs.cpp` | The setup dialogs |
| `app/src/keyboard_picture.cpp` | The picture of the keyboard |

The layouts are texts in the format of the files. Thus the program has one
parser, and a layout in the source is easy to compare with a file.

`core` has no Windows functions. The window gives `key_position()` the scan
code of the key. A number is for a place on the keyboard, and not for the
character on it. Ctrl with a letter is the exception: Ctrl+C is the key with
the letter C also on a French keyboard.

## The format of a keyboard file

    [Profile]
    id=KMP
    Description=
    [KEYBOARD]
    KEY43=[enter]
    S-KEY7="text"
    A-KEY32=macro SEND
    [OpenPCOMM]
    Layout=Standard

Each line of the section `KEYBOARD` is a key. The prefix `S-` is Shift, `C-`
is Ctrl and `A-` is Alt. This program also uses more than one prefix, for
example `C-S-KEY75`, and the prefix `N-` for a keypad key while Num Lock is
on. The number is the number of the key on a keyboard with 104 keys:

| Numbers | Keys |
| --- | --- |
| 1 to 13, 15 | The row with the digits, Backspace |
| 16 to 29 | Tab, Q to P, `[`, `]`, `\` |
| 31 to 41, 43 | A to L, `;`, `'`, Enter |
| 46 to 55 | Z to M, `,`, `.`, `/` |
| 58, 61, 64 | Left Ctrl, Space, right Ctrl |
| 75, 76, 80, 81, 85, 86 | Insert, Delete, Home, End, Page Up, Page Down |
| 79, 83, 84, 89 | Left, Up, Down, Right |
| 91, 92, 93, 96, 97, 98, 99, 101, 102, 103, 104 | Keypad 7, 4, 1, 8, 5, 2, 0, 9, 6, 3, `.` |
| 95, 100, 105, 106, 108 | Keypad `/`, `*`, `-`, `+`, Enter |
| 110, 112 to 123, 126 | Esc, F1 to F12, Pause |

The value is one of these:

| Value | Function |
| --- | --- |
| `[name]` | A function. The public programming manual of IBM Personal Communications has a list of the names |
| `"text"` or `'x'` | Type a text |
| `ansi 5b` | Type the character with this code in the Windows code page 1252 |
| `macro NAME` | Play a macro |
| `[none]` | The key does nothing |

In a VT session, `#` and a letter in a text are a control character: `#M` is
Return. `##` is one `#`.

The file has only the keys that are different from a layout. `Layout` gives
the layout: `Standard`, `Classic` or `Combined`. A file without this key comes
from a different program, and the program uses `Classic`.

When you save a file, the program keeps all lines that it does not know. A
key with a function that this program does not have keeps its text, but does
nothing.

## The profile

| Section | Key | Value |
| --- | --- | --- |
| `Keyboard` | `IBMDefaultKeyboard` | `Y` selects the classic layout |
| `Keyboard` | `DefaultKeyboard` | The path of a keyboard file. Without a folder, it is in the folder of the profile. The path can contain environment variables, for example `%MAPS%\host.kmp` |
| `OpenPCOMM` | `CombinedKeyboard` | `Y` selects the combined layout |

## Sources

The names and the default keys come from the public manuals of IBM Personal
Communications and from public examples of files. No test has used a keyboard
file from a real installation at this time.
