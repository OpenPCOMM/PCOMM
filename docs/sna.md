# Connect with SNA

Most hosts accept Telnet, and Telnet is the best selection for them. Some
hosts accept only connections with IBM Systems Network Architecture (SNA).
OpenPCOMM can connect to these hosts directly.

Display sessions and printer sessions for 3270 and 5250 hosts can use them.
The programs for Windows, macOS and Linux have SNA. The DOS program and the web
page do not have it.

## Know the limits first

**OpenPCOMM has not had a test with a real production host for SNA.** The
table tells which tests we did.

| Link type | Test |
| --- | --- |
| SDLC line of an emulated IBM 3705 | A 3270 display with IBM VTAM on an emulated mainframe |
| Ethernet (IEEE 802.2) | Our own test program only |
| IP network (Enterprise Extender) | Our own test program only |
| TCP/IP (AnyNet) | Our own test program only |

If you can test with a real host, [tell us the result](https://github.com/OpenPCOMM/PCOMM/issues).
Remove private host data first.

**SNA connections have no security.** Other computers on the network can read
the data and the passwords. Use them only on a network that you trust.

## Make a session

1. Get the values for the connection from the administrator of the host.
2. Select `File > New`.
3. Select the type of host, and then a `Link type` that starts with `SNA`.
4. Select `Link Parameters` and type the values.
5. Select `OK`.

| Link type | Values that you need |
| --- | --- |
| All | The logical unit (LOCADDR), and the block and node numbers (IDBLK and IDNUM) |
| Ethernet | The address of the host adapter (MAC) and its service access point (SAP) |
| SDLC | The host name, the port and the station address |
| Enterprise Extender and AnyNet | The host name, and the SNA names of your computer and of the host |

On Windows, Ethernet needs one more program: install [Npcap](https://npcap.com/),
or WinPcap on an old version. On Linux, install the library libpcap.

Sessions with the same values share one connection. Give each session its
own logical unit.

## Find a problem

`Communication > SNA Node Status` shows the state of each connection and of
each logical unit. `Communication > Trace` records the data of a session.

[SNA details](sna-details.md) has the technical information.
