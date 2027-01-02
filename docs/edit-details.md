# Edit details

This page is for developers and for persons who write profiles. The user
page is [Copy and paste](edit.md).

## Parts

| Part | Function |
| --- | --- |
| `core`: `Block`, `Screen::text()` | A rectangle of the screen and its text |
| `core`: `HostSession::paste()`, `erase()`, `undo()` | The edit functions, without the clipboard |
| `core`: `FieldScreen` | The input positions, their codes, and the next field |
| `core`: `table.h` | Find the cells of a table, and write SYLK and BIFF3 |
| `app`: `Editor` | The commands of the menu Edit for one window |
| `app`: `LinkServer` | The DDE server for Copy Link |
| `app`: `TerminalView` | The frame and the mouse |

## Paste rules

- A paste types each character as the keyboard does. Thus, the rules of a
  field apply, for example a field that accepts only numbers.
- The paste stops at an operator error, at the end of the screen, and when a
  field sends the screen to the host. `HostSession::paste()` returns the number of
  bytes that it used. Paste Next starts there.
- With `PasteRules::Flow::Rows`, a tab is one space. With
  `PasteRules::Flow::Fields`, a tab and a new line go to the next input field.
- If no character has an input position, the session shows the usual error.
- On a screen with 3270 partitions and on a text screen, the program types the
  text, and the rules have no function.

Cut and Clear write spaces before a character that stays in the field. They
write nulls at the end of the field, because the host does not receive nulls.

Undo writes the old codes of the input positions. Data from the host removes
the old codes, because the screen can be different.

## Table rules

1. A row that has only the characters of lines, for example `+---+`, is not a
   row of the table.
2. A column ends where all rows have a space or a vertical line.
3. One space between two words is not the end of a column. It is the end if
   the column on one of its sides has only numbers.
4. A number can have a sign at its start or end, a currency sign, commas
   between thousands and a decimal point.
5. A number that would lose characters stays a text, for example `00123` or a
   number with more than 15 digits.

SYLK and BIFF3 have only the characters of Latin-1. If a block has a different
character, the clipboard has only text. The program does not write the WK3
format.

## Copy Link

The program is a DDE server with the name `OpenPCOMM`. The topic is the
session, for example `SessionA`. The item is the block, for example
`R17C5:R19C26`. The formats are text with tabs, and SYLK. A different program
can read only the blocks that the user selected with Copy Link.

## The profile

| Section | Key | Value |
| --- | --- | --- |
| `Edit` | `TrimRectRemainAfterEdit` | `Y` keeps the frame after an edit function |
| `Edit` | `AutoCopy` | `Y` copies each block that the user marks with the mouse |
| `Edit` | `Sylk`, `Biff3` | `N` does not divide a block into cells |
| `Edit` | `MaskGridCharacter` | `N` keeps the lines of a table |
| `Edit` | `ConvertToNumeric` | `N` makes each cell a text |
| `OpenPCOMM` | `CopyOnlyMarked` | `Y` copies nothing if there is no block |
| `OpenPCOMM` | `PasteInFields` | `Y` goes from field to field |
| `OpenPCOMM` | `PasteStopsAtProtected` | `Y` stops at a protected position |
| `OpenPCOMM` | `PasteWrapsLines` | `Y` continues a long line in the next row |

## Tests and limits

`core_tests` has tests for the blocks, the paste rules, undo and the tables. A
reader for Excel files opened the BIFF3 data. Tests of the window used
Wine. In Wine 9.0, a request for a link operates between two programs, but
Wine loses the name of the block when a program asks for changes. In one
process, the changes arrive. No test has used Windows or a real spreadsheet
program.
