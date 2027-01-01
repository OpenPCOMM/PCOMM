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
| `Scs5250Reader` | Does the SCS codes of a 5250 printer |
| `HostPrinter` | The base class of the printers. It keeps the complete jobs |
| `Printer3270` | A 3270 printer. It gets SCS data (LU type 1) or 3270 commands (LU type 3) |
| `PrinterSession` | The base class of the printer sessions. It finds the end of a job and shows the state |
| `PrinterSession3270` | Connects `Printer3270` with TN3270E |
| `Printer5250`, `PrinterSession5250` | The same for a 5250 printer and TN5250E |
| `is_better_in_landscape()` | Selects the orientation of the paper |
| `fit_pages()` | Makes the pages of the host smaller for the real paper |

`Terminal3270` and `Printer3270` use the same class for structured fields and
queries, `StructuredFields`.

## The 3270 connection

The terminal type is `IBM-3287-1`. With TN3270E (RFC 2355), the program asks
for the functions BIND-IMAGE, DATA-STREAM-CTL, RESPONSES, SCS-CTL-CODES and
SYSREQ. If the host does not have TN3270E, the program uses TN3270 for
printers (RFC 1646) and sends the status after each record.

## The 5250 connection

The terminal type is `IBM-3812-1`. With a code page for two-byte characters and
without Host Print Transform, it is `IBM-5553-B01`. The program sends the settings of the
printer as environment variables (RFC 4777, section 8):

| Variable | Setting | Sent |
| --- | --- | --- |
| `DEVNAME` | The device name | If there is a name |
| `IBMMSGQNAME`, `IBMMSGQLIB` | The message queue and its library | Always |
| `IBMFONT` | The number of the font | Always |
| `IBMTRANSFORM` | Host Print Transform | Always |
| `IBMIGCFEAT` | The language of the two-byte characters | With a code page for two-byte characters |
| `IBMMFRTYPMDL` | The model | With Host Print Transform |
| `IBMPPRSRC1`, `IBMPPRSRC2`, `IBMENVELOPE` | The paper sources | With Host Print Transform |
| `IBMASCII899` | The printer has code page 899 | With Host Print Transform |
| `IBMWSCSTNAME`, `IBMWSCSTLIB` | The customizing object | With Host Print Transform |

The host sends a print record, and the program answers with Print Complete. The
program reads all data at once. Thus it answers before the job prints, and a
problem of the Windows printer does not go to the host.

## The printer of a display session

`PrinterStart` finds the time to start the printer session: when the display
has a name from the host, or shows its first screen. Then the window of the
display opens the printer session.

| Host | Link |
| --- | --- |
| TN3270E | If the printer session has no LU name, it asks with ASSOCIATE for the printer of the display. The host must have this pair in its configuration |
| TN5250E | The display sends the device name of the printer in `IBMASSOCPRT`. The name comes from `Printer device`, or from the profile of the printer session |

If a host gives the display a different name after a new connection, the
printer session connects again with this name. If the same printer session is
open already, the display uses it.

## The end of a job

| Cause | When |
| --- | --- |
| PRINT-EOJ | TN3270E with SCS-CTL-CODES or DATA-STREAM-CTL |
| Abort Output | TN3270 |
| The null print record after the last data | TN5250E |
| The Clear request | TN5250E |
| UNBIND, or the end of the connection | Always |
| A pause of 10 seconds | The host does not tell the end of a job, and `TerminateTime` is 0 |
| A pause of `TerminateTime` seconds | The profile has this value |

The fields Begin of File and End of File keep a job together. PRINT-EOJ has no
function between them.

## SCS codes of a 3270 printer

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

## SCS codes of a 5250 printer

A 5250 printer also has the codes of the table above. These codes are
different or new:

| Code | Name | Function |
| --- | --- | --- |
| `03` | ASCII Transparent | Data for the printer |
| `1A` | Unit Backspace | Goes back 1/60 inch |
| `2B D1 01` | Set GCSGID through GCID | The code page of the next characters |
| `2B D1 05` | Set Font ID | Width, and bold for some fonts |
| `2B D1 81` | Set CGCS through Local ID | The code page of the session |
| `2B D1 8A`, `2B D1 8E` | Begin and End Emphasis | Bold |
| `2B D2 01` | Set Horizontal Tab Stops | The columns of the tab stops |
| `2B D2 07` | Set Indent Level | The tab stop where a line starts |
| `2B D2 09` | Set Line Spacing | The number of half lines for a new line |
| `2B D2 11`, `2B D2 49` | Set Horizontal and Vertical Margins | Distances from the sides of the page |
| `2B D2 15` | Set Single Line Distance | Distance between lines, in 1/1440 inch |
| `2B D2 29` | Set Character Distance | Characters in one inch |
| `2B D2 40` | Set Presentation Page Size | Width and height, in 1/1440 inch |
| `2B D2 48` | Set Presentation Page Media | The paper drawer |
| `2B D4 0A`, `2B D4 0E` | Begin and End Underscore | Underline |
| `2B D4 72`, `2B D4 76` | Begin and End Overstrike | Prints a second character at the same place |

The fonts of the host have a width and the style bold. The program does not
use their design. All text has the font of the page setup.

## 3270 commands

The Write Control Character starts the print and selects 40, 64 or 80
characters in a line, or a stream with NL, CR and EM orders. Attributes and
hidden fields print as spaces. Colors print only with `Print the colors of the
screen` in the page setup.

## Transparent data

`PrintPage` keeps transparent data at its place between the characters. A
printer with a [printer definition file](printer-definition-details.md) gets
it there. A Windows printer, a PDF file and a text file do not use this data. If a job has
only transparent data, it is already in the language of a printer. Then the
program sends it to the printer without a change, or writes a file with the
extension `.prn`.

## The orientation

If a job has more than 80 usual characters in one line, the program compares
the two orientations. It selects the one with the larger text. All pages of a
job have the same orientation. `Landscape` in the page setup has priority.

## The profile

A printer session has the sections of a display of the same host. The public documents do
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
| `AutoOrient` | `Y` selects the orientation of the paper for each job |
| `TerminateTime` | The pause that ends a job, in seconds |
| `ConcatenateTime` | Jobs with a shorter pause between them are one job |

If the file does not have a key, the program uses the value of the
architecture, and not the initial value of other programs.

The section `[5250]` has the settings of a 5250 printer device:

| Key | Value |
| --- | --- |
| `WorkstationID` | The device name, if the section `[Telnet5250]` has no name |
| `MsgQueue`, `MsgLibrary` | The message queue (`QSYSOPR`) and its library (`*LIBL`) |
| `HostFont` | The number of the font (`11`). The program ignores a name, because the host needs a number |
| `HostPrintTransform` | `Y` uses Host Print Transform |
| `ManufacturerModel` | The model, for example `*HP4` |
| `PaperSource1`, `PaperSource2`, `EnvelopType` | The names of the papers, for example `*A4` |
| `ASCII899` | `Y` if the printer has code page 899 |
| `WsObject`, `WsLibrary` | The customizing object and its library |

## Limits

- There are no keys to hold the printer or to send PA1 and PA2 to the host.
- A printer of Windows does not select a paper drawer.
- The program does not rotate the text of a 5250 job. It ignores the codes for
  graphics and for characters with two bytes.
- No test used a real mainframe or a real IBM i system.

## Tests

`core/tests/data/jobs` has saved print jobs with their approved pages. Refer to
[Saved print jobs](testing.md#saved-print-jobs). The files `printer-*.txt` in
`core/tests/data/hosts` test the connection.
