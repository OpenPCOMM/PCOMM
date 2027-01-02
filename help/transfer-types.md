<!-- dialog: IDD_TRANSFER_TYPES -->
# Transfer Types

A transfer type has a name and the options of a transfer.

- `Name`: type a new name, change the options and select `Keep`. `Delete` removes the selected type.
- `Text: change between ASCII and EBCDIC (ASCII)`: clear this for files that are not text.
- `Each line is a record of the host (CRLF)`.
- `Add to the end of the file (APPEND)`.

## New files on the host

An empty field uses the usual value of the host.

- `Record format`: fixed (F), variable (V) or undefined (U).
- `Record length` and `Block size`: sizes in bytes.
- `Space on the disk`, `Primary`, `Secondary` and `Average block`: the size of a new data set on TSO.

- `Other options`: more options for the command IND$FILE.
