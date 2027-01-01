# Transfer files

You can send files to a host and receive files from it. This page is for 3270
sessions with TSO, CMS or CICS. The host must have the program IND$FILE. For
a VT session, refer to [Transfer files with a VT session](transfer-vt.md). For
a 5250 session, refer to [Transfer data with IBM i](transfer-data.md). Each session
also has an [FTP client](transfer-ftp.md).

## Send or receive a file

1. Sign on to the host, and go to its command line.
2. Select the type of host in the menu `Transfer`: `VM/CMS`, `MVS/TSO` or
   `CICS`.
3. Select `Transfer > Send File To Host` or `Transfer > Receive File From Host`.
4. Type the name of the first file. The program makes the second name and
   selects the transfer type. You can change them.
5. Select `Send` or `Receive`.

A window shows the progress. You can close it: the transfer continues, and you
can work in a different session. `Transfer > Transfer Status` opens the window again.
While files move, the keyboard has no function in this session.

When you receive a file, the old file stays until the new one is complete.

## Transfer a list of files

1. Type the names of a file, and select `Add`. Do this for each file. `Browse`
   can add more than one file at the same time.
2. If you use the list frequently, select `Save List`. Then `Open List` gets it
   the next time.
3. Select `Send` or `Receive`.

To receive files with names from the screen, copy the names to the clipboard.
Then select `Paste Names`.

## Select what the program does with a file

| Transfer type | Use |
| --- | --- |
| `Text` | Text. The host gets EBCDIC characters, and each line is a record |
| `Binary` | All other files. They do not change |
| `Append` | Text that goes to the end of a file |

`Transfer > Setup > Define Transfer Types` changes these types and makes new
ones, for example with a record length or with space on the disk.

`Templates` in the two transfer windows has rules for the names. For example, the rule
`*.cbl` and `'USER.SRC(*)'` sends `pay.cbl` to the member `PAY`.

## Change the settings

`Transfer > Setup > Miscellaneous Settings` has the folder on your computer, the
data set or disk for new names, the time limit and the packet size.

`Transfer > Setup > Translation Table` selects the code page of your text files.
The usual one is UTF-8. It can also give a character a different code on the host.

Save the session to keep these settings.

[Transfer details](transfer-details.md) has the technical information.
