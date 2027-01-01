# Host print details

This page is for developers and administrators. The user page is
[Print jobs of a host](host-printing.md). [Print details](printing-details.md)
tells how the pages go to a printer or to a file.

## The parts

All parts are in `core`.

| Part | Work |
| --- | --- |
| `HostPages` | The paper: a print head that moves and prints characters. It makes the pages |
| `ScsReader` | Does the codes of the SNA character string (SCS) |
| `Printer3270` | A 3270 printer. It gets SCS data (LU type 1) or 3270 commands (LU type 3) |
| `PrinterSession` | The base class of the printer sessions. It finds the end of a job and shows the state |
| `PrinterSession3270` | Connects `Printer3270` with TN3270E |
| `fit_pages()` | Makes the pages of the host smaller for the real paper |

`Terminal3270` and `Printer3270` use the same class for structured fields and
queries, `StructuredFields`.

## The connection

The terminal type is `IBM-3287-1`. With TN3270E (RFC 2355), the program asks
for the functions BIND-IMAGE, DATA-STREAM-CTL, RESPONSES, SCS-CTL-CODES and
SYSREQ. If the host does not have TN3270E, the program uses TN3270 for
printers (RFC 1646) and sends the status after each record.

## The end of a job

| Cause | When |
| --- | --- |
| PRINT-EOJ | TN3270E with SCS-CTL-CODES or DATA-STREAM-CTL |
| Abort Output | TN3270 |
| UNBIND, or the end of the connection | Always |
| A pause of 10 seconds | The host does not tell the end of a job, and `TerminateTime` is 0 |
| A pause of `TerminateTime` seconds | The profile has this value |

The fields Begin of File and End of File keep a job together. PRINT-EOJ has no
function between them.

## SCS codes

| Code | Name | Function |
| --- | --- | --- |
| `00` | NUL | None |
| `04` | Vertical Channel Select | Goes to the line of a channel, 1 to 12 |
| `05` | Horizontal Tab | Goes to the next tab stop. Without one, prints a space |
| `06` | Required New Line | New line, and the indent ends |
| `08` | Graphic Escape | One APL character |
| `09`, `38` | Superscript, Subscript | Moves the characters 1/3 line up or down |
| `0B` | Vertical Tab | Goes to the next vertical tab stop |
| `0C`, `3A` | Form Feed, Required Form Feed | New page |
| `0D` | Carriage Return | Goes to the left margin |
| `15`, `1C`, `1D`, `1E` | New Line, separators | New line |
| `16`, `36` | Backspace, Numeric Backspace | Goes back one column |
| `1F`, `3F` | Unit Separator, Substitute | Prints a space |
| `23` | Word Underscore | Underlines the last word |
| `25` | Line Feed | Goes down one line |
| `28` | Set Attribute | Highlight, color and character set |
| `2B C1` | Set Horizontal Format | Line length, left margin and tab stops |
| `2B C2` | Set Vertical Format | Page length, top and bottom margins, and tab stops |
| `2B C6` | Set Line Density | Distance between lines, in 1/72 inch |
| `2B C8` | Set Graphic Error Action | The character for a code without a character |
| `2B D2 29` | Set Print Density | Characters in one inch |
| `33` | Index Return | New line, and the indent ends |
| `34` | Presentation Position | Goes to a column or a line |
| `35` | Transparent | Data for the printer |
| `39` | Indent Tab | Moves this line and the next ones to a tab stop |
| `41`, `E1`, `CA` | Spaces, Syllable Hyphen | Prints a space or a hyphen |

Other codes have no function. A parameter with an error selects the initial
value. The program does not send an error to the host, because the host cannot
print the job again.

Two prints of the same character at the same place are bold. An underscore at
the place of a character is an underline.

## 3270 commands

The Write Control Character starts the print and selects 40, 64 or 80
characters in a line, or a stream with NL, CR and EM orders. Attributes and
hidden fields print as spaces. Colors print only with `Print the colors of the
screen` in the page setup.

## Transparent data

`PrintPage` keeps transparent data at its place between the characters. A
Windows printer, a PDF file and a text file do not use this data. If a job has
only transparent data, it is already in the language of a printer. Then the
program sends it to the printer without a change, or writes a file with the
extension `.prn`.

## The profile

A printer session has the sections of a 3270 display. The public documents do
not tell how other programs mark a printer session. Thus this program has its
own key: `SessionType=Printer` in the section `[OpenPCOMM]`.

The section `[printers]` has the keys of IBM Personal Communications:

| Key | Value |
| --- | --- |
| `MPP`, `MPL` | The characters in one line (132) and the lines on one page (66). The values of the page setup have priority |
| `PRTOPT1` | `Y` does not print lines without data |
| `PRTOPT2` | `Y` prints empty positions as spaces |
| `PRTOPT4` | `N` makes an empty line if a new line comes after a full line |
| `PRTOPT5` | `Y` ignores a form feed at the start of a job |
| `PRTOPT6` | `Y` prints the position of a form feed as a space |
| `FFAnyPos` | `Y` does a form feed at each position |
| `ATRN` | `Y` sends transparent data to the printer. `N` prints it as EBCDIC text |
| `TerminateTime` | The pause that ends a job, in seconds |
| `ConcatenateTime` | Jobs with a shorter pause between them are one job |

If the file does not have a key, the program uses the value of the
architecture, and not the initial value of other programs.

## Limits

- There are no keys to hold the printer or to send PA1 and PA2 to the host.
- A printer of Windows does not select a paper drawer.
- No test used a real mainframe.

## Tests

`core/tests/data/jobs` has saved print jobs with their approved pages. Refer to
[Saved print jobs](testing.md#saved-print-jobs). The files `printer-*.txt` in
`core/tests/data/hosts` test the connection.
