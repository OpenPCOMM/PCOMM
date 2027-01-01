# FTP details

This page is for developers. It tells how the FTP client operates. The user page is
[Move files with FTP](transfer-ftp.md).

## Parts

The library `ftp` has no MFC. No part waits: the owner calls `run()` again and again.

| Part | Function |
| --- | --- |
| `FtpReplyReader`, `FtpReply` | The answers of the host |
| `read_ftp_facts`, `read_ftp_list` | The lists of files |
| `FtpClient` | The connection. It does one operation at a time |
| `FtpText` | The ends of the lines of a text file |
| `FtpSettings` in `core` | The values in the profile, in the section `[OpenPCOMM.FTP]` |
| `FtpDialog` in `app` | The window. It has a list of operations, and gives them to `FtpClient` |

## Protocol

The program uses RFC 959 and 1123 (FTP), 2428 (`EPSV`), 3659 (`MLSD`), 2640 (UTF-8) and
4217 (TLS).

- The host gives the port for the data (passive mode). The program tries `EPSV` first,
  then `PASV`. It does not have the active mode.
- The data goes to the same IP address as the commands. The program ignores the
  address in the answer to `PASV`, because a bad host could give the address
  of a different computer. A host name can also have more than one address.
- A name from the user cannot contain the end of a line. Thus it cannot contain a second command.
- The name of a file from the host loses its path and the characters that
  Windows does not permit. Thus a bad host cannot write to a different folder.
- A received file has the extension `.part` until it is complete.
- After 60 s without data, the program ends the connection.

### TLS

With `Explicit`, `AUTH TLS` must be good before the program sends the user ID. With `Implicit`,
TLS starts first. In both modes, the data connections also use TLS (`PROT P`). If the host refuses
this, the program does not continue without TLS.

Many hosts want the data connection to continue the TLS session of the commands. This
shows that the two connections have the same user. `TlsLink::session()` and
`TlsLink::resume()` do this, with the TLS of Windows and with mbedTLS. Wine does
not continue sessions, thus such a host refuses the data connection there.

### Lists of files

If the host has `MLSD`, its list has a fixed form. Else the program uses `LIST`. It
knows these forms:

- UNIX
- Windows
- IBM i, for objects, members and folders
- z/OS, for data sets, members and jobs

A line with a different form becomes the name of a file.

## Window

The window puts new lines in the log and the progress only ten times each
second. Before this change, 100 small files needed 15.6 s in Wine, and now they need 0.5 s.
The cause was the time to draw the log.

## Tests

`ftp/ftp_tests` has the tests. The host in `ftp/tests/test_ftp.cpp` gives its answers one
byte at a time. The tests include the forms of the lists, a refused password, a host without
TLS, incorrect names, a stop, and a host that does not answer.

The program also moved files with vsftpd 3.0.5 and pyftpdlib. These tests had
`Explicit` with TLS 1.2 and 1.3, `Implicit`, and no security. vsftpd accepted only data connections
that continue the TLS session. Binary files and UTF-8 text were the same after a transfer in both
directions.

| 10 MB of random bytes, January 2027 | Send | Receive |
| --- | --- | --- |
| No security | 0.01 s | 0.02 s |
| TLS 1.3 | 0.07 s | 0.06 s |

The server was on the same computer, thus the network has no effect.

A test with a real mainframe, a real IBM i and real Windows is not done. The forms of
their lists come from the public manuals.
