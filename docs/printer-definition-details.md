# Printer definition details

This page is for developers, and for persons who write a printer definition
file. The user page is [Print](printing.md).

## The parts

| Part | Work |
| --- | --- |
| `PrinterDefinition` | Reads the file. It gives the code for each function and for each character |
| `DefinitionOutput` | Writes pages with these codes. It is one of the outputs in [Print details](printing-details.md) |
| `PageSender::send_codes()` | Reads the file and sends the result to the printer. The printer driver does not change the data |
| `printers/*.def` | The files that come with the program |

## The file

The program reads the text format that IBM publishes in the manuals of Personal
Communications and Host On-Demand:

    BEGIN_MACROS
    ESC EQU 1B                    /* A short name for bytes */
    END_MACROS
    START_JOB=ESC @
    LINE_SPACING_RATIO=180
    SET_VARIABLE_LINE_DENSITY=ESC 3 value

| Value | Meaning |
| --- | --- |
| `1B` | Two digits are a hexadecimal byte |
| `027` | Three digits are a decimal byte |
| `@` | One character is this character |
| `ESC` | The bytes of a macro |
| `value`, `byte-value` | The number for the function, as one byte |
| `word-value(HL)`, `word-value(LH)` | The number as two bytes, with the high or the low byte first |
| `decimal-characters` | The number as digits |

A comma at the end of a line continues the value on the next line.

## The functions

| Field | Use |
| --- | --- |
| `START_JOB`, `END_JOB` | The start and the end of a job |
| `CARRIAGE_RETURN`, `LINE_FEED`, `FORM_FEED` | The moves. The initial values are `0D`, `0A` and `0C` |
| `FORM_FEED_AT_END_OF_JOB` | `NONE` sends no form feed after the last page |
| `SET_PAGE_LENGTH`, `PAGE_LENGTH_TYPE?` | The length of the page, in lines, or with `INCH` or `6INCH` in inches or 1/6 inch |
| `SET_n_LINES_PER_INCH`, `SET_n_CHARACTERS_PER_INCH` | The sizes that the printer has |
| `SET_VARIABLE_LINE_DENSITY`, `LINE_SPACING_RATIO` | The distance between two lines, and its units in one inch |
| `FORWARD_HORIZONTAL_SKIP`, `HORIZONTAL_PEL` | A small move to the right, and its units in one inch |
| `FORWARD_VERTICAL_STEP_FEED`, `VERTICAL_PEL` | A small move down, and its units in one inch |
| `SET_PORTRAIT_ORIENT`, `SET_LANDSCAPELEFT_ORIENT` | The orientation |
| `SELECT_DRAWER1`, `SELECT_DRAWER2` and so on | The paper drawer that the host selects |
| `START_HIGHLIGHT_...`, `END_HIGHLIGHT_...` | `INTENSE`, `UNDERLINE` and `REVERSE_VIDEO` |
| `START_COLOR_...`, `END_COLOR_...` | The colors |
| `START_DOUBLE_WIDTH_CHARACTER`, `END_DOUBLE_WIDTH_CHARACTER` | Characters with double width |

## The characters

The initial code of a character is its code in code page 850. A file can change
it in three ways: with the name (`E_ACUTE_SMALL=82`), with the code in code page
850 (`82=65`) or with the code of the host (`EBCDIC_51=82`). The printer must use
the same code page. `START_JOB` is a good place for its code. A character
without a code prints as `?`.

## The sizes

The program uses the largest characters of the printer that are not wider than
the characters of the page. All places on the line change with this size. If
the printer cannot do small moves down, the places of the lines change with the
distance between two lines.

A printer with `SET_LANDSCAPELEFT_ORIENT` has sheets of paper. The pages of a host
become smaller if they are larger than the sheet, and the page setup has
effect. Other printers have continuous forms. The pages of a host then keep
their sizes, and the printer has its own margins.

## The limits

- The program does not read compiled files (`.pdt`).
- Pictures do not print.
- The program ignores fields that are not in the table. Examples are the
  fields for double-byte characters, for fonts with a number (`SET_GFID`) and
  for data that goes to the printer without a change (`ASCII_PASSTHRU?`,
  `EBCDIC_PASSTHRU?`).

## Tests

`printer_definition_test.cpp` examines the format, the errors and the bytes for
each function. It also reads all files in `printers`.

The output of `pcl5.def` was examined with GhostPCL, an interpreter for PCL. The
bytes of `escp2.def` were compared with the public ESC/P reference manual. A
test with a real printer is not done.

A benchmark with 1000 lines of 120 characters needs 1.0 ms.
