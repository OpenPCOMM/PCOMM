# Macro details

This page is for developers and for persons who write macros. The user page is
[Macros](macros.md).

## The file

Each line has one step. The lines before the first step can have a name and a
value, for example `Description =Sign on`. A line that starts with `;` is a
comment. The file is UTF-8, UTF-16 or the Windows code page 1252.

| Step | Function |
| --- | --- |
| `[name]` | A function, for example `[enter]` or `[tab field]`. The names are the same as in a [keyboard file](keyboard-details.md) |
| `"text` | Type a text. A quote at the end of the line is necessary only if the text ends with a space or a quote |
| `macro NAME` | Play a different macro, then continue |
| `[input]`, `[input nd]` | Ask the user for a text. `nd` does not show the characters |
| `[pause]` | Wait for one second |
| `[wait app]` | Wait for the first screen |
| `[wait inp inh]`, `[wait sys]` | Wait until the keyboard is not locked |
| `[wait trn]` | Wait until the host answers |
| `wait 10 sec` | Wait for a time. The units are `msec`, `sec`, `minute`, `hour` and their long forms |
| `wait 10 sec until CONDITION` | Wait for a condition, but not longer than the time |
| `wait while CONDITION` | Wait until the condition is not true |
| `label NAME`, `goto NAME` | Continue at a different place |
| `run PROGRAM` | Start a program on this computer |
| `express APPLICATION` | Select the host application for express logon |
| `[quit]` | Stop all macros |

These are the conditions. The first row and the first column are 1.

| Condition | True if |
| --- | --- |
| `cursor at (R,C)` | The cursor is there |
| `"text"` | The text is on the screen |
| `"text" at (R,C)` | The text starts there |
| `"text" at cursor` | The text is directly before the cursor |
| `FieldAttribute VALUE at (R,C)` | A field attribute is there. The value has no function |

In a VT session, `#` and a letter in a text are a control character.

The names of the steps come from the public manuals of IBM Personal
Communications and from public examples. No public document gives the form of
`label` and `run`, thus files with them can be different. `express` and
`at cursor` are only in this program. If a file has a step that the program
does not know, the macro does not start, and a message shows the line.

A file can also have a script. Refer to [Script details](scripts-details.md).

## How a macro plays

`MacroPlayer` in `core` does the steps. It never waits in a function. The
window calls `run()` after data from the host, and ten times each second.

- A key or a text waits until the host unlocks the keyboard. Thus, a macro
  without wait steps also operates.
- If the time of a wait step ends, the macro continues.
- If the screen does not accept the input, the macro stops, and a message
  shows the line.
- A macro can start a maximum of 31 other macros inside each other.
- One call of `run()` does a maximum of 100 steps. Thus, a loop cannot stop the
  program.

## How the record operates

`MacroRecorder` gets the input when the session uses it. If the user types
before the host answers, the recorder gets these keys after the answer.

- After a key that sends the screen, the recorder writes `[wait inp inh]` and a
  wait step for the place of the cursor. In a VT session, it writes a wait step
  for the prompt.
- A mouse click becomes cursor keys.
- Paste becomes `[edit-paste]`. The recorder does not write the text.

## Passwords

In a 3270 or 5250 session, the recorder writes `[input nd]` for each field that
does not show its characters. It does not keep the characters.

A VT session has no fields. When the user presses Enter, the recorder looks if
the text is on the screen before the cursor. If it is not there, the recorder
writes `[input nd]`. As a result, it can also write `[input nd]` for two or more
keys that a full-screen program does not show. Change these lines in the
editor.

## Express logon

Select `Use express logon` before you record the sign-on to a 3270 host. The
recorder then writes `)USR.ID(` and `)PSS.WD(`. The host replaces them. Refer
to [Secure connections](security.md).

## The profile

The key `StartMacro` in the section `OpenPCOMM` has the name of the macro that
plays when the user connects. It does not play when the program connects again
after an error, because a wrong password could then lock the user.
