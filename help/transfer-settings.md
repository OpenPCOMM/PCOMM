<!-- dialog: IDD_TRANSFER_SETTINGS -->
# Transfer Settings

- `Host type`: TSO, CMS or CICS.
- `Host program`: the usual name is IND$FILE.
- `Data set (TSO) or disk (CMS)`: where new names on the host start.
- `Folder on this computer`: where the program looks for files without a folder.
- `Press Clear before the command`: some hosts need an empty screen.
- `Packet size, in bytes`: a larger packet is faster, but not all hosts accept it.
- `Time without an answer, in seconds`: then the transfer ends. 0 has no limit.
- `Pause between files, in milliseconds`: use a pause if the host loses the start of a file.
