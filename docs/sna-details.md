# SNA details

This page is for developers and administrators. The user page is
[Connect with SNA](sna.md).

## The parts

The library `sna` has the SNA node. It has no functions of MFC, and it does
not use the clock of the computer in the tests. An SNA session gives its
messages to `Session` as Telnet records. Thus the displays and the printers
have no different code for SNA.

| Part | Work |
| --- | --- |
| `SnaLink`, `Gateway3270`, `Gateway5250` | Connect a logical unit to a session of the program |
| `NodeTable` | Keeps the nodes. Sessions with the same settings share a node |
| `Node`, `DependentLu`, `HalfSession` | The physical unit, its logical units and the sessions with applications |
| `PathControl2`, `PathControl3` | The headers FID2 and FID3, and the segments |
| `DataLink` | The base class of a connection that carries the messages of one node |
| `SdlcLink`, `LlcLink` | SDLC, and IEEE 802.2 type 2 |
| `DlurLink` | 3270 units in LU 6.2 sessions (DLUR) |
| `WorkstationLink` | 5250 devices in LU 6.2 sessions, as an IBM 5494 controller |
| `PeerNode`, `PeerSession` | The LU 6.2 sessions and their conversations |
| `Carrier` | The base class of a path for LU 6.2 sessions |
| `FrameCarrier`, `HprCarrier`, `AnyNetCarrier` | SDLC and Ethernet, Enterprise Extender, and AnyNet |
| `rtp::Connection`, `RateSender` | The transport protocol of High-Performance Routing, and its control of the speed |

`PcapPort`, `UdpPort` and `TcpPort` send the data. The tests replace them
with a host in the same program.

## The connection for each type of host

| Link type | 3270 | 5250 |
| --- | --- | --- |
| SDLC | PU type 2.0. With LU 6.2: DLUR | PU type 1. With LU 6.2: IBM 5494 |
| Ethernet | PU type 2.0. With LU 6.2: DLUR | PU type 1. With LU 6.2: IBM 5494 |
| Enterprise Extender | DLUR | IBM 5494 |
| AnyNet | DLUR | IBM 5494 |

The 3270 sessions are LU types 1, 2 and 3. The 5250 sessions are LU types
4 and 7.

Select `Use LU 6.2 sessions` for an IBM i system on Ethernet, because the
IBM 5494 is the usual controller for these systems on a local network.

## The profile

`Link` in the section `[Communication]` selects the link type: `sna-ethernet`,
`sna-sdlc`, `sna-ee` or `sna-anynet`. The host name and the port are in the
section for the type of host, the same as for Telnet. The other keys are in
the section `[OpenPCOMM]`.

| Key | Value |
| --- | --- |
| `SNAUnit` | The address of the logical unit: 1 to 254 for 3270, and 0 to 62 for 5250 |
| `SNABlock` | IDBLK, three hexadecimal digits. Without it: `05D` for 3270, `045` for 5250, and `073` for 5250 with LU 6.2 |
| `SNANumber` | IDNUM, five hexadecimal digits |
| `SNAMaxData` | The longest part of a message, 265 to 4105. Without it, the usual length for the link type |
| `SNAAdapter` | The network adapter |
| `SNAHostAddress`, `SNAOwnAddress` | The MAC addresses. Without your address, the address of the adapter |
| `SNAHostSAP` | The service access point of the host. The usual value is `04` |
| `SNAStation` | The address of the SDLC station. The usual value is `C1` |
| `SNAPeer` | `1` uses LU 6.2 on Ethernet and SDLC |
| `SNAName`, `SNAHostName` | The complete names of the two nodes, for example `NET.NAME` |
| `SNAMode` | The mode for 5250 with LU 6.2. The usual mode is `QRMTWSC` |

## Ports and rights

| Link type | Necessary |
| --- | --- |
| Ethernet | Npcap, WinPcap or libpcap, and the right to use the adapter |
| SDLC | A TCP connection to the port of the emulated line |
| Enterprise Extender | UDP ports 12000 to 12004 in the two directions |
| AnyNet | TCP port 397 and UDP port 397 in the two directions. The host also starts TCP connections to this computer |

Permit these ports in the firewall. Only one program can use the ports of
Enterprise Extender or AnyNet on a computer. On Linux, a port below 1024 needs
a special right.

## Limits

General:

- There is no compression and no encryption of SNA sessions.
- X.25, SDLC on a serial port, asynchronous and twinaxial connections are not
  in the program. We do not have this hardware, thus we cannot test them.
- VTAM on MVS 3.8 does not accept a message in more than one segment. Set
  `MAXDATA` on the two sides to a length that is sufficient for the largest input.

Enterprise Extender:

- The host must be the next node. A route through a third node is possible
  only if the host gives it in the answer to the route request.
- The node that gives the DLUR service must be the host that you connect to.
- If the network path fails, the connection ends. It does not change to a
  different path.
- The speed control uses the base mode, and not the responsive mode.

AnyNet:

- All units use one host address. The program does not find the address of a
  unit in a name server.
- 3270 sessions need a host with a DLUR service. The specification also has
  a method without DLUR, and the program does not have it.

IBM 5494:

- The public manuals do not give all values of the messages between the
  controller and IBM i. The identifier of the records, the name of the
  transaction program and the use of brackets come from the examples in the
  manual SC30-3533. A real IBM i system can show that a value is different.

## Tests

`sna/sna_tests` has byte-level tests of each layer, with the bytes from the
public manuals. Refer to [Tests and measurements](testing.md).

These tests were done by hand, and are not in this repository:

| Host | Link type | Result |
| --- | --- | --- |
| VTAM on MVS 3.8, with a network control program in an emulated IBM 3705 | SDLC, 3270 display | The units start, and start again after an error. The logon text, the start of a session, an application panel, typed input and the end of a session operate. TSO stops with an error on this host when it takes the session, thus there is no result for TSO. There is no test of a printer |
| A test host program of this project | Ethernet, with two virtual adapters | 3270 and 5250 displays start and accept input |
| A second test host program of this project | Enterprise Extender and AnyNet, on a virtual network | 3270 displays with DLUR, and 5250 displays as an IBM 5494, start, accept input and end |

The last two programs use the same public documents as the library. If we did
not understand a document correctly, these tests cannot show it. Thus do not
say that Ethernet, Enterprise Extender or AnyNet operates until a test with a
real host is done.

## Measurements

`sna_tests` simulates a path with a speed of 2000 Kbps and a delay of 40 ms, and
sends 1.2 MB with the transport protocol of Enterprise Extender. A perfect
path needs 4.8 s.

| Path | Time |
| --- | --- |
| Without errors | 5.2 s |
| With 2 % loss and a changed order of the packets | 16.7 s |

## Sources

- SNA Formats, GA27-3136
- SNA: Sessions Between Logical Units, GC20-1868
- SNA LU 6.2 Reference: Peer Protocols, SC31-6808
- Token-Ring Network Architecture Reference, SC30-3374
- IBM 5250 Functions Reference Manual, SA21-9247
- IBM 5494 Remote Control Unit Functions Reference, SC30-3533
- [RFC 2353](https://www.rfc-editor.org/rfc/rfc2353.html), APPN/HPR in IP Networks
- X/Open C521, [XMPTN: Access Node](https://pubs.opengroup.org/onlinepubs/009647899/toc.pdf)
- X/Open C522, [XMPTN: Data Formats](https://pubs.opengroup.org/onlinepubs/009647799/toc.pdf)
