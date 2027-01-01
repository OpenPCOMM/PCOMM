# Languages: details

This document is for programmers. Users read
[Chinese, Japanese and Korean](languages.md).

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
