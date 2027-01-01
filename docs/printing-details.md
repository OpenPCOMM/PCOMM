# Print details

This page is for developers and administrators. The user page is
[Print](printing.md).

## The parts

Each print job becomes pages, and each output writes these pages. Thus each
source can use each output. All parts are in `core`, without functions of
Windows, except `WindowsPrinter`.

| Part | Work |
| --- | --- |
| `PrintPage`, `PrintRun`, `PrintPicture` | Text and pictures at their places on paper. The unit is 1/1440 inch |
| `PrintGrid` | Calculates the size of the characters for a page setup |
| `PrintScreen`, `print_screens()` | Makes pages from copies of screens |
| `PrintText`, `print_pages()` | Makes pages from the text of a VT host |
| `TextOutput` | Writes the pages as text in UTF-8 |
| `PdfOutput`, `TrueTypeFont` | Writes the pages as a PDF file with the font |
| `PrinterDefinition`, `DefinitionOutput` | Write the codes of a [printer definition file](printer-definition-details.md) |
| `WindowsPrinter` in `app/src/printer.cpp` | Draws the pages on a printer |
| `PageSender`, `PrintController` in `app/src/printing.cpp` | Select the output, and do the commands of the window |

## The size of the characters

With automatic values, a page has the width of the longest line, from 80 to 132
characters. The font is not larger than 10 characters and 6 lines for each
inch. If more than one screen must be on a page, the lines are smaller. A
screen stays on one page if the page is large enough.

If you set the number of characters in one inch and the text is too wide, the
end of the line of a screen does not print. The text of a VT host continues on
the next line.

## The PDF file

The file has the characters of the font that the job uses, thus it is small and
looks the same on all computers. The text stays text: you can find it and copy
it. If the license of the font does not permit a copy, or if the font is not a
TrueType font, the file uses Courier. That font has only the characters of code
page 1252.

Boxes are lines and not characters, thus they have no spaces between the rows.
A picture uses run lengths to make the file smaller.

## The profile

These keys are in the section `[OpenPCOMM]`:

| Key | Value |
| --- | --- |
| `PrintTo` | `Printer`, `PDF` or `Text` |
| `Printer` | The name of the printer. Without it, the default printer |
| `PrintAsk` | `Y` shows the dialog of Windows before each job |
| `PrintFile` | The file. Without a path, it goes in the folder of the profile |
| `PrintDefinition` | The printer definition file. Without a path, it is in the folder of the profile |
| `PrintAppend` | `Y` adds each job to the end of a text file |
| `PrintPaper` | The paper of a PDF file: `Letter`, `Legal`, `Executive`, `Ledger`, `A3`, `A4`, `A5`, `B4`, `B5` or `Listing` (14 7/8 by 11 inches) |
| `PrintLandscape` | `Y` puts the long side at the top |
| `PrintMargin` | The margins in 1/1000 inch |
| `PrintFont` | The name of a font with a fixed width |
| `PrintCPI`, `PrintLPI` | The characters and the lines in one inch. 0 is automatic |
| `PrintColumns`, `PrintLines` | The characters in one line and the lines on one page. 0 is automatic |
| `PrintScreens` | The screens on one page, from 1 to 8 |
| `PrintSkipEmpty` | `Y` does not print the empty lines of a screen |
| `PrintColor` | `Y` prints the colors of the screen |
| `PrintPictureDivisor` | 1 to 4. The picture is 1/1 to 1/4 as wide as the paper |
| `PrintPictureOnWhite` | `Y` prints the background as white paper |

## Tests

`print_page_test.cpp` examines the pages, the PDF file and the font. The tests
in Wine used a printer of CUPS and examined the PostScript file.
