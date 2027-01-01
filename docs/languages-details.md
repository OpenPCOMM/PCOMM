# Languages: details

This document is for programmers. Users read [Languages](languages.md).

The first sections are about Chinese, Japanese and Korean. The last one is about
[Arabic and Hebrew](#arabic-and-hebrew).

## Code pages

`CodePage` has the one-byte characters. `CodePage::double_byte()` gives a
`DoubleBytePage` if the code page also has two-byte characters.

| Code page | One byte | Two bytes |
| --- | --- | --- |
| 930, 1390 | 290 | 300 |
| 939, 1399 | 1027 | 300 |
| 933, 1364 | 833 | 834 |
| 935, 1388 | 836 | 837 |
| 937 | 37 | 835 |

`tools/make-codepages.py double` makes `double_byte_tables.cpp` from the tables of
x3270. Equal rows of 256 characters are in the file one time. The program makes
the table from Unicode to the host code when it needs the table the first time.

Some characters have more than one Unicode number, for example the wave dash and
the full-width tilde. The program accepts the two numbers.

## Fields

| Type of field | 3270 | 5250 |
| --- | --- | --- |
| Shift codes around the text (`Shifted`) | Attribute X'FE' with the value 1 | Field control word X'8280' (open) |
| Shift codes of the host only (`Existing`) | No attribute X'FE' | - |
| Attribute for each character (`Attribute`) | Character set X'F8' | - |
| Only two-byte characters (`Only`) | Character set X'F8' of the field | X'8200', or X'8220' with shift codes |
| The first character selects the type (`Either`) | - | X'8240' |

`FieldScreen::DoubleByteEditor` does the keys for all these fields. It keeps each
character complete, and it adds and removes Shift Out (X'0E') and Shift In
(X'0F'). `FieldScreen::cell_parts()` tells the function of each position.

A 5250 display has the type `IBM-5555-C01` with these code pages. A 5250 printer
has the type `IBM-5553-B01`, and `IBM-3812-1` with Host Print Transform.

Word wrap of a 5250 field has no function with a two-byte code page.

## Input method

`InputMethod` in `app` puts the composition window at the cursor. The view takes
the completed text from `WM_IME_COMPOSITION`, thus the ANSI program also gets
characters that are not in its code page. The program finds the functions of
`imm32.dll` at run time.

## Print

`ScsReader` uses pairs of bytes between Shift Out and Shift In, and after Set
Attribute with the character set X'F8'. The two shift codes print as spaces. A
wide character uses two columns of `HostPages`, and its `PrintRun` has the mark
`wide`.

`PdfOutput` uses a character of the selected font if the font has it. Else it
uses a standard font name for the language, and the PDF reader supplies the
font. The selected font can be in a collection (TTC).

A printer definition file has one-byte code pages only. A two-byte character
becomes a question mark.

## File transfer

IND$FILE changes each byte with its fixed table. `TransferText` sends the bytes
that become X'0E', the pairs and X'0F' on the host. Each line closes its shift
codes. The length of a record includes these codes.

## Limits

- LOAD MATRIX of a 5250 host and the extension characters of a 5250 printer have
  no function.
- The PC code pages have one byte for each character. Use UTF-8.

## Tests

- `core/tests/double_byte_test.cpp` has the examples of the manuals GA23-0059
  (chapter 12) and SC30-3533 (appendix A), and a test with random keys.
- The jobs `*-double-byte.txt` in `core/tests/data/jobs` have the approved pages.

## Arabic and Hebrew

`tools/make-codepages.py icu` makes `icu_codepage_tables.cpp` with the code pages
420, 12712 and 16804 from the tables of ICU. The file has the notice of Unicode.
The code pages 424 and 803 come from x3270. `CodePage::right_to_left()` tells if a
code page has Arabic or Hebrew letters.

### Order

The host keeps the characters in the order of the columns. `bidi.h` has the
functions between this order and the order in which a person reads the text:

- `change_order()` follows the main rules of the Unicode bidirectional algorithm
  (UAX #9), for one line without control characters. The rule N0 for brackets is
  in it.
- `shape_arabic()` selects the shape of each Arabic letter. Lam and Alef become one
  character.
- `CodePage::from_shape()` finds the code of a shape. If the code page does not
  have the shape, it uses a similar one.

`Screen::text()` gives the order of the reader. `Screen::characters()` and the
programming interfaces give the order of the columns.

### Keyboard

`BidiKeyboard` is between `Session` and the terminal. It operates only if the code
page has Arabic or Hebrew letters. It keeps the text that the user types now. For
each new character it does these steps:

1. Put the character at the end of the text, and find the shapes and the order.
2. Write the codes at the positions of the text.
3. Type the last code after them with the usual function of the terminal. Thus all
   checks of the field stay the same.
4. Put the cursor at the place of the next character.

The text ends at the end of the row or of the field, when the cursor moves, and when
the host sends data. Backspace removes the last character of the text.

### Direction of the screen and of a field

`Screen::set_right_to_left()` only changes the view. `Screen::show()` gives the
cells like a mirror image, and the signs with two forms, for example (, change too.
`Screen::shown()` changes a position, a block or a group of cells between the
screen and the view.

`FieldScreen::turn_field()` changes the order of the cells in the field for one key,
and `straighten()` changes it back. Between these two calls, all edit functions
operate from right to left. A field with a sign position and a continued field
cannot turn.

These flags are in the first data byte of the 5250 order Start of Header
(SC30-3533):

| Flag | Function |
| --- | --- |
| X'80' | The cursor goes from right to left |
| X'40' | The user can reverse the screen. OpenPCOMM always permits it |
| X'20' | The display shows the screen from right to left |

Field control words for the direction of one 5250 field are not in the public
manual, and the program ignores them.

### View

One code is often for two shapes of a letter. `Screen::show()` selects the correct
one from the letter at the right. Windows changes the order of letters that go
together in one call, thus `piece_end()` gives each letter its own call. The page for
browsers uses `unicode-bidi: bidi-override`.

The 32-bit program changes the bytes of `WM_CHAR` with the code page of the selected
keyboard, not with the one of Windows.

### Tests

`core/tests/bidi_test.cpp` has tests for the order, the shapes, the code pages, the
keys and the 5250 flags, and a test with random keys.
