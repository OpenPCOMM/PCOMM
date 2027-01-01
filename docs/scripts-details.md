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
Library. VBScript, Lua and [other programs](interfaces-details.md#automation-objects)
use the same objects. In the names of the members, upper case and lower case
letters are the same.

A script has these names:

| Name | Function |
| --- | --- |
| `autECLSession` | The session that plays the script |
| `ThisSessionName` | The letter of the session |
| `autECLMacro(NAME)` | Play a macro and wait for its end |
| `CreateObject(CLASS)` | Make a different object, for example `PCOMM.autECLConnList` |

| Object | Function |
| --- | --- |
| `autECLSession` | A session, with the objects `autECLPS`, `autECLOIA`, `autECLWinMetrics` and `autECLXfer` |
| `autECLPS` | The screen, with the list `autECLFieldList` |
| `autECLOIA` | The information line |
| `autECLWinMetrics` | The window |
| `autECLXfer` | File transfer |
| `autECLConnList`, `autECLConnMgr` | The list of the sessions. Start and stop a session |
| `autECLScreenDesc`, `autECLScreenReco` | Describe a screen, and find it |

A new object needs `SetConnectionByName(LETTER)` or `SetConnectionByHandle(NUMBER)`
before you use its session. The objects with a session have the properties of
the connection, for example `Name`, `Ready` and `CommStarted`, and the methods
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
| `WaitForAttrib`, `WaitWhileAttrib` `(ROW, COLUMN, VALUE, MASK, PLANE, TIME, WAIT_FOR_INPUT)` | Wait for an attribute. The plane is 1 for the text, 2 for the color, 3 for the field attribute or 4 for the extended attribute |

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

The events, for example `RegisterKeyEvent`, are only for other programs. A
script in the emulator has no events in this version.

Before a Lua script starts a session or transfers a file, the program asks the
user for permission.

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
| `ScriptObject` | An object with a list of members and events. The languages know only this class |
| `ScriptLink` and `SessionPart` | The common members of the objects that have a session |
| `ScriptHost` | The functions that the objects need from the program |
| `run_lua` | Connects the objects to Lua |
| `Dispatch`, in `app` | Connects the objects to COM for the languages of Windows and for other programs |
| `ScriptRunner`, in `app` | The `ScriptHost` of the Windows program for one script |
| `AutomationServer`, in `app` | Gives the objects to other programs |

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

`app/tests/automation_test.cpp` tests the objects and the events from a different
program, in Wine. Refer to
[the programming interfaces](interfaces-details.md#tests).

The VBScript part in the emulator has no automatic test. We tested it in Wine: a sign-on, the
changed arguments of `SearchText`, an error with its line, and `Quit`. In Wine,
`Quit` cannot interrupt a loop without objects, because Wine does not have this
function.
