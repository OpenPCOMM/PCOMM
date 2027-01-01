# DOS details

This document is for programmers. For the use of the program, refer to
[OpenPCOMM for DOS](dos.md).

## Build

    tools/setup-toolchain.sh ~/clang-retro dos32
    export CLANG_RETRO=~/clang-retro
    cmake --preset dos32
    cmake --build --preset dos32

The program is `build/dos32/dos/openpcom.exe`. It is a 32-bit program with
the DOS/32A extender in the same file. Give the text of the DOS/32A license
with the program. The CI artifact has the licenses of all runtime libraries.

## Parts

| Directory | Contents | DOS functions |
| --- | --- | --- |
| `dos/ui` | The menus, the dialogs, the painter and the class `Program` | No |
| `dos/src` | The screen, the keyboard and the mouse, and `main` | Yes |
| `dos/tests` | Tests of `dos/ui`, which operate on Linux | No |

`core` and `link` are the same as in the Windows program.

- `Console` is the base class of the screen, the keyboard and the mouse.
  `DosConsole` uses the hardware. The tests use `FakeConsole`.
- `Layer` is the base class of each window over the session: `MenuBar`,
  `ListWindow` and `Dialog`. The program gives the events to the top layer.
  The sessions continue to get data at the same time.
- `Field` is the base class of each field in a dialog.
- `TerminalPainter` changes the cells of a session to text mode. It changes
  only the cells that are new. A color that a VT host defines shows as the most similar
  one of the 16 colors.

## Main loop

DOS runs one program, and the threads are cooperative. `Program::step` does
the work that is possible and does not wait. Then `DosConsole::idle` gives
the time to the other threads. `TcpLink` looks for the host address in a
thread, which also starts the network. Thus the menus operate while the
program waits for DHCP.

## Keyboard

The program reads the keys with the BIOS functions 10h and 11h of INT 16h.
The BIOS gives no key for Ctrl or Alt alone. `ModifierWatch` finds them from
the state in the BIOS data area.

`chord_of()` in `dos/ui/key_map.cpp` changes a code of the BIOS into the
number of a key. The `KeyboardMap` of the session gives the function. The
`Keys` menu and the help use the same map.

## Display

| Screen of the host | Text mode |
| --- | --- |
| 24 x 80 | 25 rows, font of 16 lines |
| 27 x 132 | 43 x 132 (VESA), or 28 x 80 |
| 32 x 80, 43 x 80 | 50 x 80, font of 8 lines |
| 62 x 160 | 60 x 132 (VESA), or 50 x 80 |

If the mode is smaller than the screen, the picture follows the cursor.

- The palette of the VGA display has the exact colors of the profile.
- Text mode has no underline in color. An empty underlined position shows
  the character `_`.
- The characters are those of code page 437. A letter that is not in the
  code page shows without its accent. Other characters show as `?`.
- Separators between columns do not show.

## Tests

`dos_tests` tests the keys, the dialogs and the full program without
hardware:

    cmake --build --preset linux --target dos_tests
    ctest --preset linux -R dos_tests

`tools/dos-smoke.py` starts FreeDOS in QEMU with a 486, 4 MB of memory and
an NE2000 card. It plays a 3270 host script with the real keyboard, uses a
5250 session and the mouse, and ends the program. CI does this test also. It
needs `qemu-system-x86` and `mtools`, and it downloads FreeDOS and the
drivers one time:

    tools/dos-smoke.py build/dos32/dos/openpcom.exe --picture screen.png

## Measurements

| Item | Value |
| --- | --- |
| Size of the program | 0.9 MB |
| Smallest memory in the test | 3 MB |

These times are for one key in a 24 x 80 screen, in DOSBox 0.74. The
speed of a real computer can be different.

| DOSBox cycles | Similar computer | All cells convert | Only new cells convert |
| --- | --- | --- | --- |
| 6000 | 386, 33 MHz | 90 ms | 38 ms |

## Not tested

- A real computer. All tests use QEMU and DOSBox.
- The VESA text modes. QEMU and DOSBox do not have them, thus only the
  function that selects a different mode has a test.
