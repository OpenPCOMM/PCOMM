# The keyboard

Each key of the PC can do a function of the host keyboard, type a text or
play a macro. You select a layout and change only the keys that you want.

To open the setup, select `Assist > Keyboard Setup` or the `Map` button.

## Layouts

| Layout | Use it for |
| --- | --- |
| Standard | All sessions. Enter sends, and Ctrl+C, Ctrl+X and Ctrl+V are as in other Windows programs |
| Classic | The habits of a terminal. The right Ctrl key sends, and the Enter key goes to the next line |
| Combined | One layout for 3270 and 5250 sessions |
| From a file | Your own keys. The program reads the keyboard files (`.kmp`) of IBM Personal Communications |

A VT session has only the standard layout.

The menu `Assist > Host Keys` shows the PC key for each host key. You can
also click a host key there.

## Change a key

1. Select a layout, then click `Customize`.
2. Click a key in the picture of the keyboard. To change the digits of the
   numeric keypad, select `Num Lock` first.
3. In the list on the left, select the key alone or with Shift, Ctrl or Alt.
4. On the right, select a function, a text or a macro. Click `Assign`.
5. Click `OK` and save the file. The session uses it immediately.

To use the keys each time, save the session. The keys that you cannot
change are Shift, Alt, Caps Lock, Num Lock, Scroll Lock and Print Screen.

Do not write a password in a key. The file is not secret.

## The keys of a 3270 session

This is the standard layout:

| Key | Function |
| --- | --- |
| Enter, keypad Enter | Enter |
| Left Ctrl alone | Reset |
| Right Ctrl alone, Shift+Enter | New line |
| Tab, Shift+Tab | Next field, field before |
| Alt+Right, Alt+Left | Next word, word before |
| Alt+Up, Alt+Down | Move the cursor faster |
| F1 to F12, Shift+F1 to Shift+F12 | PF1 to PF12, PF13 to PF24 |
| Page Up, Page Down | PF7, PF8 |
| Alt+Insert, Alt+Home, Shift+Page Up | PA1, PA2, PA3 |
| Pause | Clear |
| Esc, Shift+Esc | Attention, system request |
| Home | The first input field |
| Keypad End | The end of the text in the field |
| End | Erase to the end of the field |
| Shift+End, Alt+End | Erase the field, erase all input |
| Ctrl+Delete | Delete a word |
| Insert | Insert mode |
| Shift+Insert, Shift+Home | Dup, field mark |
| Ctrl+F9 | Cursor select |
| Ctrl+C, Ctrl+V | Copy, paste |
| Ctrl+Home | Change the rule lines |
| Alt+Enter | Use the full display, or go back to the window |
| Alt+Enter, Alt+Shift+Enter | Change the direction of the screen, of the field (Arabic and Hebrew only) |
| Ctrl+F10, Alt+F11 | Cursor blink, cursor shape |
| Alt+Page Up | The next session |

In the classic layout, the right Ctrl key is Enter and the Enter key is New
line. Page Up, Page Down and Ctrl with a letter have no function.

## The keys of a 5250 session

A 5250 session has these differences:

| Key | Function |
| --- | --- |
| Right Ctrl alone, keypad Enter | Field Exit |
| Keypad + and keypad - | Field Plus, Field Minus |
| Shift+Enter, Ctrl+Enter | New line |
| F1 to F12, Shift+F1 to Shift+F12 | Command keys 1 to 24 |
| Page Up, Page Down | Roll Down, Roll Up |
| Alt+F1 | Help |
| Ctrl+Pause | Print on the host |
| Alt+Pause | Test request |
| Ctrl+F11 | Cursor shape |
| Keypad End | Erase to the end of the field |

In the classic layout, the right Ctrl key is Enter and the Enter key is
Field Exit.

In the combined layout, the keys are the ones of a 5250 session, but the
right Ctrl key is New line.

The keys of a VT session are in [The VT display](vt.md#keys).

For the format of the files, refer to [Keyboard details](keyboard-details.md).
