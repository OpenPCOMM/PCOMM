# Transfer files with a VT session

A VT session can send files to a UNIX or Linux host, a bulletin board or a
different host that has XMODEM, YMODEM, ZMODEM or Kermit.

## If the host has ZMODEM

Use ZMODEM if you can. It is fast, and it is the easiest one.

- To receive files, type `sz` and the names of the files on the host. The program sees
  this and asks you for a folder. Select `Receive`.
- To send files, type `rz` on the host. The program asks you for the files.
  Select `Send`.

## Use the menu

1. Select `Transfer > Send File To Host` or `Transfer > Receive File From Host`.
2. Select the protocol.
3. Select the files to send, or the folder for the files of the host.
4. If the program of the host does not operate yet, select `Type this command
   on the host first`. You can change the command.
5. Select `Send` or `Receive`.

A window shows the progress. While files move, the keyboard has no function in
this session.

If a file with the same name is in the folder, the program keeps it. The new
file gets a number, for example `notes (2).txt`.

## Select a protocol

| Protocol | Use |
| --- | --- |
| `ZMODEM` | Use it if the host has it. It can continue a file after an error |
| `YMODEM` | Many files, with their names |
| `YMODEM-G` | The same, but faster. It stops at the first error of the line |
| `XMODEM-1K`, `XMODEM` | One file for each transfer. You type its name. The end of the file can have more bytes |
| `Kermit` | Hosts with the program Kermit |

`Transfer > Setup > Miscellaneous Settings` has the protocol, the folder, and the
question about ZMODEM. Save the session to keep these settings.

[Transfer details](transfer-details.md#protocols-for-vt-sessions) has the technical
information. For a mainframe, refer to [Transfer files](transfer.md).
