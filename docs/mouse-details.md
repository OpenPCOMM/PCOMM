# Mouse details

This page is for developers and administrators. The user page is
[The mouse and the keypad](mouse.md).

## The order of the functions

If the host of a VT session uses the mouse, it gets all clicks. Shift marks a
block also then. In all other sessions, a click does the first function of this
list that it has:

1. The function in the mouse file.
2. A hotspot, for the left button without Shift and Ctrl.
3. The light pen, for one click of the left button. The program looks at the
   designator: `?`, `>`, `&`, a space or a null in a 3270 field, or the field
   control word in a 5250 field.
4. The usual function. The left button moves the cursor or marks a block.

A single left click does its function when the button goes up, and only if the
mouse did not move. Each other click does its function when the button goes
down.

## How the program finds a hotspot

- A word ends at a space. Brackets, quotes and punctuation at its two ends are
  not in the word.
- An address starts with `http://`, `https://` or `www.`. The program opens
  no other types of addresses.
- The name of a function key is `PF`, `FP` or `F` with a number. A letter
  cannot follow it. A number alone must have an equals sign after it. In a VT
  session, 1 to 4 are PF1 to PF4, and 6 to 20 are F6 to F20.
- The case of a macro name has no function.

The program examines the full screen only if the hotspots show as buttons. This
takes approximately 0.06 ms for a screen with 27 rows and 132 columns.

## The files

A keypad file has the extension `.pmp`:

    [Profile]
    id=PMP
    [OpenPCOMM]
    Rows=4
    Columns=3
    [Pad1]
    Button1=[pf1]
    Label1=Help
    Color1=FFFF80

The sections are `Pad1` to `Pad4`. Rows and columns are from 1 to 10.

A mouse file has the extension `.mmp`:

    [Profile]
    id=MMP
    [OpenPCOMM]
    MouseFile=1
    [Mouse]
    Right=[keypad]
    C-S-Left2="text"

The keys are `Left`, `Right` and `Middle`. `C-` is Ctrl, `S-` is Shift, and `2` is
a double click. The actions are the same as in a
[keyboard file](keyboard-details.md).

IBM Personal Communications uses the same extensions, but no public document
gives the format of its files. The program tells you if a different program made
a file.

## The profile

| Section and key | Value |
| --- | --- |
| `[Poppad] DefaultPoppad` | The keypad file |
| `[OpenPCOMM] MouseFile` | The mouse file |
| `[OpenPCOMM] LightPen` | `Y` if a click selects a field for the light pen |
| `[OpenPCOMM] HotspotAddress`, `HotspotKeys` | `N` to stop these hotspots |
| `[OpenPCOMM] HotspotMacros`, `HotspotWords`, `HotspotEnter` | `Y` to use these hotspots |
| `[OpenPCOMM] HotspotShow` | `Y` to show hotspots as buttons |
| `[OpenPCOMM] ResponseTime` | `Y` to show the response time |

## The response time

The time starts when the program sends a request and locks the keyboard. It ends
when the host unlocks the keyboard. If the connection ends first, there is no
result. A new connection starts a new average. A VT session does not lock the
keyboard, thus it has no response time.

## Design

| Class | Function |
| --- | --- |
| `Keypad`, `MouseMap`, `HotspotFinder`, `ResponseTime` | The data and the rules, in `core` |
| `PointerController` | Connects them to the window of a session |
| `ButtonGrid` | Shows buttons, in the keypad and in its setup |
| `ActionFileDialog` | The base class of the setup dialogs that have a file |
