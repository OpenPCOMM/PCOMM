# Script details

This page is for developers and for persons who write scripts. The user page is
[Scripts](scripts.md).

## The file

A script is a `.mac` file with this start:

    [PCOMM SCRIPT HEADER]
    LANGUAGE=LUA
    DESCRIPTION=Sign on
    [PCOMM SCRIPT SOURCE]

`LANGUAGE` is `LUA`, `VBSCRIPT` or a different script language of Windows. If
a script has an error, the message shows the number of the line in the file.

## The objects

The names of the objects come from the public manual of the Host Access Class
Library. VBScript and Lua use the same objects. In
the names of the members, upper case and lower case letters are the same.

| Name | Function |
| --- | --- |
| `autECLSession` | The session that plays the script |
| `ThisSessionName` | The letter of the session |
| `autECLMacro(NAME)` | Play a macro and wait for its end |

`autECLSession` has the objects `autECLPS` for the screen and `autECLOIA` for
the information line. All three have the properties of the connection, for
example `Name`, `Ready` and `CommStarted`, and the methods
`StartCommunication` and `StopCommunication`.

### autECLPS, the screen

| Member | Function |
| --- | --- |
| `NumRows`, `NumCols` | The size of the screen |
| `CursorPosRow`, `CursorPosCol` | The place of the cursor |
| `SetCursorPos(ROW, COLUMN)` | Move the cursor |
| `SendKeys(TEXT, ROW, COLUMN)` | Type a text with keys, for example `"DEMO[tab]"`. The names are the same as in a [macro](macros-details.md). Write `[[` for the character `[` |
| `SetText(TEXT, ROW, COLUMN)` | Put a text in an input field |
| `GetText(ROW, COLUMN, LENGTH)` | Read the screen |
| `GetTextRect(ROW, COLUMN, LAST_ROW, LAST_COLUMN)` | Read a rectangle |
| `SearchText(TEXT, DIRECTION, ROW, COLUMN)` | Find a text. The direction is 1 for forward and 2 for back. It writes the place to `ROW` and `COLUMN` |
| `StartMacro(NAME)` | Play a macro and wait for its end |
| `Wait(TIME)` | Wait |
| `WaitForCursor`, `WaitWhileCursor` `(ROW, COLUMN, TIME)` | Wait for the cursor |
| `WaitForString`, `WaitWhileString` `(TEXT, ROW, COLUMN, TIME, WAIT_FOR_INPUT, CASE)` | Wait for a text. Without a row and a column, it can be at each place |
| `WaitForStringInRect`, `WaitWhileStringInRect` `(TEXT, ROW, COLUMN, LAST_ROW, LAST_COLUMN, TIME, WAIT_FOR_INPUT, CASE)` | Wait for a text in a rectangle |
| `WaitForAttrib`, `WaitWhileAttrib` `(ROW, COLUMN, VALUE, MASK, PLANE, TIME, WAIT_FOR_INPUT)` | Wait for a 3270 field attribute. This version knows only plane 3 |

### autECLOIA, the information line

| Member | Function |
| --- | --- |
| `InputInhibited` | 0 if the keyboard is not locked, 1 for a wait for the host, 2 for no connection, 5 for an error |
| `InsertMode`, `MessageWaiting`, `CommErrorReminder` | The indicators |
| `Numeric`, `Alphanumeric` | The type of the field at the cursor |
| `WaitForAppAvailable(TIME)`, `WaitForSystemAvailable(TIME)` | Wait for the first screen |
| `WaitForInputReady(TIME)` | Wait until the keyboard is not locked |
| `WaitForTransition(INDEX, TIME)` | Wait until the keyboard indicator changes |

Rows and columns start with 1. All times are in milliseconds. A wait method
returns false if its time ends first. Without a time, it waits until the
script stops.

These parts are not in this version:

- A script can use only its own session.
- The events, for example `RegisterKeyEvent`.
- The objects for file transfer and windows, and the use of the objects from
  other programs. Step 9 of the [roadmap](roadmap.md) adds them.

## Differences in Lua

- `SearchText` changes its arguments in VBScript. In Lua, it returns the new
  values after the result: `local found, row, column = space.SearchText("MENU", 1, 1, 1)`.
- You can write a dot or a colon before the name of a method.
- `MsgBox(TEXT)` and `print(TEXT)` show a message.
- `InputBox(TEXT, HIDDEN)` asks for a text. If `HIDDEN` is true, it does not
  show the characters. It returns `nil` if the user does not answer.
- The libraries `string`, `table`, `math`, `utf8` and `coroutine` are there.
  `io`, `os`, `debug`, `require`, `load`, `loadfile` and `dofile` are not there.

## The second language

VBScript is an option that Windows 11 installs, and Microsoft plans to remove
it. Thus, the program needs a language that does not come from Windows.

| Language | Result |
| --- | --- |
| Lua 5.4 | Selected. It is small, builds with all our compilers, has the MIT license, and can operate without functions for files |
| JScript | It is also a part of Windows, and it is as old as VBScript |
| JavaScript with a small engine, for example QuickJS | Also possible, but Lua has less code to correct and to keep safe |
| Python | It needs its library of files, and it has no safe mode |

## Design

`script` is a library without MFC.

| Class | Function |
| --- | --- |
| `ScriptObject` | An object with a list of members. The languages know only this class |
| `ScriptHost` | The functions that the objects need from the program |
| `run_lua` | Connects the objects to Lua |
| `Dispatch`, in `app` | Connects the objects to COM for the languages of Windows |
| `ScriptRunner`, in `app` | The `ScriptHost` of the Windows program |

A script has its own thread. Only the thread of the window uses the session:
each use is a message to the window. Thus, the window operates while a script
waits.

`Quit` stops a script at its next use of an object. It also interrupts Lua
and VBScript in a loop without objects. When a window closes, it waits for a
maximum of five seconds for the end of the script.

Lua is compiled as C++. Its errors are then exceptions, and the objects of the
program are deleted correctly. Lua accepts only source text, because compiled
code from a file can damage the memory of the program.

## Tests

`script/script_tests` plays Lua scripts with a 3270 session and compares the
bytes for the host. It does not use the network or the time of the computer.

The VBScript part has no automatic test. We tested it in Wine: a sign-on, the
changed arguments of `SearchText`, an error with its line, and `Quit`. In Wine,
`Quit` cannot interrupt a loop without objects, because Wine does not have this
function.
