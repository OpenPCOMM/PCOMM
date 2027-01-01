# Languages

OpenPCOMM shows the text of IBM mainframes and IBM i in many languages. Select the
`Host code page` in `Communication > Configure`. Ask the operator of your host for
the correct number.

- [Language of the program](#language-of-the-program)
- [Chinese, Japanese and Korean](#chinese-japanese-and-korean)
- [Arabic and Hebrew](#arabic-and-hebrew)

## Language of the program

The menus, windows and messages are available in English, French, German, Italian,
Japanese, Portuguese (Brazil) and Spanish. The program uses the language of Windows.
To select a different one, use `Appearance > Language`, then start the program again.

### Limits

- Native speakers did not examine the texts. If a text is not correct, please tell us
  or [correct it](translations.md).
- The names of keys, the errors of scripts, and the traces stay in English.
- The DOS program and the web page are in English only.
- On Windows 95, 98 and ME, a language shows only if that Windows has its letters.

## Chinese, Japanese and Korean

OpenPCOMM shows the two-byte characters of IBM mainframes and IBM i. You can
type, copy, print and transfer them.

| Language | Host code page |
| --- | --- |
| Japanese | 930, 939, or with the euro sign 1390, 1399 |
| Korean | 933, or with the euro sign 1364 |
| Simplified Chinese | 935, or with the euro sign 1388 |
| Traditional Chinese | 937 |

### Type text

Use the input method of Windows, as in other programs. Its text shows at the
cursor. Press Enter in the input method to put the text on the screen.

A wide character uses two columns. In some fields, the first wide character also
adds one column before and one column after the text. The program adds and
removes these columns.

If you see `X  Not for this field`, the field accepts only wide characters, or
only usual ones. Press Reset and type a correct character.

### Print and PDF

Select a font with your language in the page setup, for example MS Gothic. The
PDF file then has its own copy of the characters. With a different font, the
computer that opens the PDF file must have a font for them.

### Limits

- The DOS program does not show two-byte characters.
- Files for a transfer must be in UTF-8.
- EHLLAPI programs cannot read two-byte characters. ECL Automation programs and
  macros can.
- No test used a real host.

## Arabic and Hebrew

| Language | Host code page |
| --- | --- |
| Arabic | 420, or with the euro sign 16804 |
| Hebrew | 424, or with the euro sign 12712. Old hosts use 803 |

Type as in other programs. The letters go from right to left, and numbers and
Latin words go from left to right. Each Arabic letter gets the correct shape.
Copied and pasted text has the usual order.

| Key | Function |
| --- | --- |
| Alt+Enter | Show the screen from right to left, or from left to right |
| Alt+Shift+Enter | Change the direction of the field of the cursor |

Use Alt+Enter if the words on the screen are in the opposite order. An IBM i can
select the direction itself.

### Limits

- After you move the cursor into a word, a new Arabic letter does not join with the
  old ones.
- On a screen from left to right, a copy has a number at the left of a Hebrew or
  Arabic word before this word.
- Files in PDF show these letters only if the selected font has them.
- The DOS program does not show these letters.
- No test used a real host.

Technical information is in [Languages: details](languages-details.md).
