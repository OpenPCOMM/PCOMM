# OpenPCOMM for DOS

The DOS program connects to 3270 and 5250 hosts over a network card. The
host screen fills the display, and the menus open over it. A maximum of
26 sessions can operate together.

## What you need

- A 386 or later with 4 MB of memory and a VGA display.
- MS-DOS, FreeDOS or a compatible system.
- A network card with its packet driver.
- Optional: a mouse and its driver.

## Start the program

1. Load the packet driver of the network card, for example
   `NE2000 0x60 10 0x300`.
2. Type `OPENPCOM`.
3. Type the name of the host in the field `Host` and press Enter.

To open saved sessions, give their names: `OPENPCOM PROD.WS TEST.WS`.

The program gets its network address automatically (DHCP). This can take
15 seconds. To use a fixed address, make the file `WATTCP.CFG` in the same
directory:

    my_ip = 192.168.1.50
    netmask = 255.255.255.0
    gateway = 192.168.1.1
    nameserver = 192.168.1.1

## Menus and keys

Press Alt to open the menus. You can also press Alt and the first letter of
a menu, or click on the last row.

The program uses the keyboard layout of the session, or its keyboard file.
[The keyboard](keyboard.md) tells the keys. These keys are different:

| Key | Function |
| --- | --- |
| Ctrl+Home | Clear |
| Ctrl+Pause | Clear in a 3270 session |
| Ctrl+Tab | Next session |

DOS gives no signal for the Pause key, thus Clear uses different keys. To see
the keys of the session, select `Keyboard` in the `Help` menu.

To change a key, make a keyboard file with the Windows program. Put the
`.KMP` file in the directory of the sessions. Keys for copy and paste, for
macros and for the look of the cursor have no function in DOS.

## Saved sessions

A saved session is a `.WS` file. The Windows program uses the same files.
The name has a maximum of 8 characters.

## What is not available

- VT hosts, printing and file transfer. They come with the steps of the
  [roadmap](roadmap.md).
- Secure connections (TLS). The program does not open a profile that needs
  them. The Windows program has them.
- A 132-column screen on a display without a 132-column text mode. The
  program then shows 80 columns and follows the cursor.

[DOS details](dos-details.md) tells how the program operates.
