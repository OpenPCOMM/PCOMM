# Chinese, Japanese and Korean

OpenPCOMM shows the two-byte characters of IBM mainframes and IBM i. You can
type, copy, print and transfer them.

1. Open `Communication > Configure`.
2. Select the `Host code page` of your language.

| Language | Host code page |
| --- | --- |
| Japanese | 930, 939, or with the euro sign 1390, 1399 |
| Korean | 933, or with the euro sign 1364 |
| Simplified Chinese | 935, or with the euro sign 1388 |
| Traditional Chinese | 937 |

Ask the operator of your host for the correct number.

## Type text

Use the input method of Windows, as in other programs. Its text shows at the
cursor. Press Enter in the input method to put the text on the screen.

A wide character uses two columns. In some fields, the first wide character also
adds one column before and one column after the text. The program adds and
removes these columns.

If you see `X  Not for this field`, the field accepts only wide characters, or
only usual ones. Press Reset and type a correct character.

## Print and PDF

Select a font with your language in the page setup, for example MS Gothic. The
PDF file then has its own copy of the characters. With a different font, the
computer that opens the PDF file must have a font for them.

## Limits

- The DOS program does not show two-byte characters.
- Files for a transfer must be in UTF-8.
- EHLLAPI programs cannot read two-byte characters. ECL Automation programs and
  macros can.
- No test used a real host.

Technical information is in [Languages: details](languages-details.md).
