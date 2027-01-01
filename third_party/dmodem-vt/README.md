# VT and file transfer code of D-Modem

These files are from [D-Modem/gui](https://github.com/D-Modem/gui). The
file `COMMIT` has the commit that they come from. Do not change them here.
Send a correction to D-Modem/gui, then start `tools/update-dmodem-vt.sh`.

The files `vt*` are the terminal. The files `xfer*` are the protocols
XMODEM, YMODEM, ZMODEM and Kermit, and `zstd_codec.*` is the compression that
ZMODEM can use. The program for DOS and the web page do not have the
protocols, because each transfer needs a thread.

## License

Copyright (C) 2026 D-Modem Authors. The license is AGPL-3.0-only. Their
owner also permits the use of the files `vt*` and `util*` under the commercial
license of OpenPCOMM. This permission does not include the files `xfer*` and
`zstd_codec.*` yet.

`vt_data.c` also contains data from other projects:

| Data | Origin | License |
| --- | --- | --- |
| The character sets | The Legacy Computing mappings of Rebecca Bettencourt | The notice is in `vt_data.c` |
| The 8x8 and 8x16 glyphs | Unscii | Public domain |
| The fonts of the machines | Synchronet ciolib, `src/conio/allfonts.c`. Copyright Rob Swindell and its contributors | LGPL-2.0-or-later. The text is in `syncterm-fonts-LGPL-2.0.txt` |

The commercial license of OpenPCOMM does not change the license of these
fonts.
