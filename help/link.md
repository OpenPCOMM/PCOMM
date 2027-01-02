<!-- dialog: IDD_LINK -->
# Link Parameters

The connection with the host.

- `Host name or address`: for example host.example.com or 192.0.2.1.
- `Port`: the usual number is 23. Many hosts use 992 for secure connections.
- `Security`: without security, other computers on the network can read your data and your passwords. With TLS, the connection is secure. Ask the administrator of the host which method the host uses.
- `Certificates` selects your certificate and the issuers that you trust.
- `Connect when the session starts`: clear this to start each connection yourself with `Communication > Connect`.
- `Connect again after an error`: the program tries again until it gets a connection.
- `Keep-alive signal`: some networks end a connection without data. The signal prevents this. Type the time between two signals in seconds.
