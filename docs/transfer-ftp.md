# Move files with FTP

Each session has an FTP client. It moves files between your computer and a host
with an FTP server, for example a mainframe, an IBM i system or a UNIX system. You
can use the session at the same time.

## Connect

1. Select `Transfer > FTP Client`.
2. Type the host and your user ID. For public files, the user ID is `anonymous`.
3. Select the security. If you do not know it, try `TLS` first, and then
   `TLS at the start`.
4. Select `Connect`, and type your password. The program does not save it.

If you save the session, its profile keeps the other values.

## Move files

Your files are on the left, and the files of the host are on the right.

1. Go to the correct folders. Open a folder with a double-click, or type
   its name and press `Enter`.
2. Select the files. Hold `Shift` or `Ctrl` to select more than one.
3. Select `Send` or `Receive`.

The program asks before it replaces a file. It does not move a complete folder:
open the folder and select its files.

`File type` tells what occurs with the lines of a text file:

| Type | Use |
| --- | --- |
| `Automatic` | The name tells the type. For example, `.txt` and `.csv` are text |
| `Text` | The lines get the correct ends. A mainframe or IBM i also changes the characters |
| `Binary` | The file does not change |

For the files of a mainframe and for the members of IBM i, select the type
yourself, because their names do not tell it. Select `Ask for the names` to
give a file a different name.

## Other functions

`New Folder`, `Rename` and `Delete` change the files of the host. You cannot undo
`Delete`. `Command` sends your own command. For example, `SITE RECFM=FB LRECL=80` selects
the records of a new data set on a mainframe.

The list at the bottom shows each answer of the host, without your password.

## Security

Use TLS. Without it, other computers on the network can read your password and
the files. The program asks before it connects without TLS. It also asks if the
certificate of the host has a problem. Refer to
[Secure connections](security.md#when-the-certificate-has-a-problem).

[FTP details](transfer-ftp-details.md) has the technical information.
