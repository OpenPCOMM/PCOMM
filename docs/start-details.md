# Start options and batch files

## Options

The options start with `/` or `-`. Capital letters and small letters are the
same. Put the options before or after the files.

| Option | Function |
| --- | --- |
| `/S=x` | Give the session the letter `x`. If a different session has the letter, the session does not start |
| `/V=name` | Move the windows to the places of a [view](session-window.md#the-window) |
| `/M=name` | Play a macro after the first connection, and not the macro of the profile |
| `/I` | Start the window minimized |
| `/H` | Start with a hidden window. The session manager or `Window > Show` shows it |
| `/P=file` | The same as a file without an option |
| `/Stop=x` | Stop the session with the letter `x` |
| `/Stop=all` | Stop all sessions |
| `/Q`, `/R` | Permitted for old command lines. They have no function |

With more than one file, `/S` is for the first session only. Put quotes around
a value with spaces:

    openpcomm.exe "C:\My profiles\payroll.ws" "/M=log on"

`/Stop` operates on the sessions of the program that is active. A session with
changes can ask the user before it stops. On macOS and Linux, each start of the
program has its own sessions, thus `/Stop` has no function there.

## Batch files

A batch file (`.bch`) is a text file of IBM Personal Communications that starts
more than one session. OpenPCOMM reads it:

- A line with `PCSWS.EXE`, `PCOMSTRT.EXE` or `openpcomm.exe` starts a session with
  the options of the table.
- If the profile of a line is not in its folder, the program looks in the folder
  of the batch file. Thus you can copy the files from a different computer.
- A line with a different `.exe`, `.com`, `.bat` or `.cmd` file starts that
  program. OpenPCOMM first shows these lines and asks you. On macOS and Linux,
  these programs do not start.
- Each other line is a remark.

OpenPCOMM does not write batch files. To start your own sessions together, save a
[group](session-window.md#groups).

## Views

The file `views.ini` in the folder of the profiles has the views, with a maximum
of 9. The program finds a window by the letter of the session.

    [View1]
    Name=Morning
    Session1=10 20 640 480 0 1 16 Courier New

`Session1` is session A, and `Session27` is session a. The values are left, top,
width, height, the state (0 window, 1 minimized, 2 maximized), 1 for an automatic
font, the height of the font, and the name of the font.
