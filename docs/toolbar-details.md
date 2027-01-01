# Toolbar details

This page is for developers and administrators. The user page is
[The session window](session-window.md#change-the-toolbar).

## The file

A toolbar file has the extension `.bar`:

    [Profile]
    id=BAR
    [OpenPCOMM]
    ToolBarItems=4
    [ToolBar]
    Item1=PrintScreen
    Item2=Separator
    Item3=Action
    Button3=[pf3]
    Label3=Exit
    Item4=Copy

A toolbar has a maximum of 64 items. An item is one of these names:

- `PrintScreen`, `Copy`, `Paste`, `Send`, `Receive`, `Display`, `Color`,
  `Map`, `Record`, `Stop`, `Play`, `Quit`, `Clipboard` or `Index`.
- `Separator`: a space between two buttons.
- `Action`: a button of the user. `Button` and the number of the item give the
  action, and `Label` and the number give the text. The actions are the same as
  in a [keyboard file](keyboard-details.md).

The program ignores a name that it does not know.

IBM Personal Communications uses the same extension, but no public document
gives the format of its files. The program tells you if a different program made
a file.

## The profile

| Key in `[OpenPCOMM]` | Value |
| --- | --- |
| `ToolbarFile` | The toolbar file. Without this key, the session has the standard toolbar |
| `ToolbarStyle` | 0 pictures and text, 1 pictures, 2 text |
| `Toolbar` | `N` hides the toolbar |

## Design

| Class | Function |
| --- | --- |
| `ToolbarLayout` | The items and the file, in `core`. Its buttons are of the class `ActionButton`, the same as in the keypad |
| `SessionToolbar` | The window with the buttons |
| `ToolbarController` | Makes the window again when the settings change, and does the actions |
| `ToolbarSetupDialog` | The setup. It inherits from `ActionFileDialog`, the same as the setup of the keypad and of the mouse |

`tools/make-toolbar.py` draws the pictures. The type `ToolbarPart` gives their
order. To add a button, add its name, its command and its picture.
