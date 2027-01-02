<!-- dialog: IDD_SNA -->
# SNA Parameters

The connection with a host that uses SNA without Telnet. Get these values from the administrator of the host. A field that the link type does not use is not available.

- `Logical unit (LOCADDR)`: the number of your unit. It is 1 to 254 for a mainframe, and 0 to 62 for IBM i. Each session needs a different number.
- `Block number (IDBLK)` and `Node number (IDNUM)`: the host finds your computer with these hexadecimal digits.
- `MAXDATA`: the largest size of a message.

## Ethernet

- `Adapter`: the network adapter of your computer.
- `Address of the host (MAC)`: 12 hexadecimal digits.
- `Your address (MAC)`: an empty field uses the address of the adapter.
- `Service access point (SAP)`: the usual value is 04.

## Host on an IP network

- `Host name or address`, `Port` and `Station address (SDLC)`.

## LU 6.2

- `Use LU 6.2 sessions`: a 5250 session and a dependent LU requester need this.
- `Your name (NET.NAME)` and `Name of the host (NET.NAME)`: the SNA names of the two nodes.
- `Mode for 5250 sessions`: an empty field uses the usual name, QRMTWSC.

SNA has no security. Use it only on a network that you trust.
