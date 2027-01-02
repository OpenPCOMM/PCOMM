<!-- dialog: IDD_PRINTER_3270 -->
# Session Parameters for a 3270 printer

- `Host code page`: the characters of the host.
- `LU or pool names`: the names of the printer on the host. An empty field lets the host select a name.
- `Use TN3270E if the host has it`: a printer session usually needs this.

## 3270 data (LU type 3)

- `Do not print lines without data`: this saves paper. Forms usually need all lines.
- `Print empty positions as spaces at the end of a line`.
- `Form feed at each position, not only at the start of a line`.
- `Form feed prints as a space`.
- `A new line after a full line makes an empty line`.

Change one of these settings only if the lines on the paper are not in the correct place.

## All print jobs

- `Ignore a form feed at the start of a job`: this prevents an empty first page.
- `Transparent data has codes for the printer`: the host program makes the codes of your printer.
- `Print wide jobs on landscape paper`.
- `End a job after a pause (seconds, 0 is automatic)`: use this if the last page prints late.
- `Join jobs with a shorter pause (seconds, 0 is never)`: small jobs print as one job.
