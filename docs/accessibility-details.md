# Details of accessibility

Refer to [accessibility](accessibility.md) for the instructions.

## The interface for screen readers

The program uses Microsoft Active Accessibility (`IAccessible`). Windows
gives its objects also to programs that use UI Automation. The parts that
Windows paints, such as menus and fields, have their usual objects. The
program has its own objects for the windows that it paints:

| Window | Object | Children |
| --- | --- | --- |
| Screen of a session | The name is the title of the window, and the value is the full text | One text for each row, and one for the information area |
| Picture of the keyboard | The name is the label | One button for each key |
| Keypad, and the picture in its setup | The name is the label | One button for each button |

The screen sends these events:

- `EVENT_OBJECT_FOCUS` when the cursor goes to a different row.
- `EVENT_OBJECT_NAMECHANGE` for each row that changes, and for the
  information area.

The program also moves the hidden text cursor of Windows to the cursor of the
session. A magnifier uses it to follow the cursor.

A field that the host does not show, for example a password, has no
characters on the screen. Thus the screen reader gets spaces.

`oleacc.dll` and the function `NotifyWinEvent()` are not in all versions of
Windows. The program looks for them when it runs, thus it starts without them.

The class `WithAccessibility` in `app/src/accessibility.h` adds the objects to
a window. `ItemWindow` is the base of the pictures with buttons, and has the
functions for the arrow keys.

## Colors

The contrast is the one of WCAG 2.1. Each text on the screen has a contrast
of 7 to 1 or more if the high contrast of Windows is on. The function
`readable_color()` mixes a color with black or white until the contrast is
sufficient. Thus red stays red. The background and the usual text have the
colors of Windows.

With a high contrast, the toolbar shows texts without pictures, and the keypad
does not use its own colors.

## Labels

A screen reader uses the label before a field as its name. Some fields have a
label that does not show. `openpcomm /check-dialogs FILE` looks for a field
without a label, and for one that the key Tab cannot select. CI does this for
each change.

## Tests

`app/tests/accessibility_test.cpp` starts the program and reads its windows as
a screen reader does. `tools/interface-smoke.sh` runs it in Wine.

## Limits

- The programs for Linux, the Mac, DOS and the web do not have objects for a
  screen reader.
- The screen reader does not say which fields of the screen are protected.
- Windows 95 has no Active Accessibility until you install it.
