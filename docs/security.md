# Secure connections

A secure connection uses TLS. It hides the data from other computers, and
it makes sure that the host is the correct one. The Windows program has
secure connections for 3270, 5250 and VT sessions.

## Make a connection secure

1. Select `Configure` in the `Communication` menu, then `Link Parameters`.
2. Select the type of security:

   | Type | Use |
   | --- | --- |
   | `TLS at the start` | The host has a special port for TLS, usually 992 |
   | `TLS after the host asks (Telnet)` | The host starts TLS on the normal port |

3. If the host wants your certificate, select `Certificates`.

The status bar shows the result:

| Text | Meaning |
| --- | --- |
| `Secure, TLSv1.3` | The data is encrypted, and the certificate is correct |
| `TLSv1.3, not verified` | The data is encrypted, but you accepted a certificate that has a problem |
| `Not secure` | Other computers can read the data and the passwords |

To see the certificate, select `Security of the Connection` in the
`Communication` menu.

## When the certificate has a problem

The program stops the connection before it sends data. It shows the
certificate and the cause, for example a certificate that is too old. Ask
the administrator of the host to compare the SHA-256 fingerprint. Connect
only if it is correct.

If you select `Always trust this certificate in this session`, the profile
keeps the fingerprint. The program then accepts this certificate only. To
remove it, select `Forget` in the `Certificates` dialog.

If your organization has its own issuer, do not accept each certificate.
Add the certificate of the issuer to Windows, or select its PEM file as
the issuer file.

## Your certificate

| Selection | Source |
| --- | --- |
| `None` | The program sends no certificate |
| `Automatic` | Windows finds a certificate that the host accepts |
| A name in the list | One certificate in the Windows store. Certificates on smart cards are also in this list |
| `From a file` | A PEM file with the certificate and its private key |

If the private key has a password, the program asks for it for each
connection. It does not save the password.

## Kerberos

An IBM i host can use your Windows account in place of a user name and a
password. Select `Kerberos` as the sign-on method in the session
parameters of a 5250 session.

- Your computer must be in the network domain, and you must sign on to
  Windows with your network account.
- The IBM i host must have a Kerberos service with the name
  `krbsrv400/HOST`, and a map from your account to a user profile.

If Windows gives no ticket, the status bar shows the cause, and the host
shows its sign-on screen.

## Express logon

With express logon, a mainframe uses your certificate in place of a user
name and a password. Type the name of the host application in the session
parameters of a 3270 session, and select your certificate in the link
parameters.

On the logon screen, type `)USR.ID(` as the user name and `)PSS.WD(` as the
password. The host replaces these texts with your user name and with a
password for one use. A [macro](macros-details.md#express-logon) can do this.

## Passwords

- A profile never contains a password.
- A trace shows `**` in place of these data:
  - The text in the input fields that do not show their characters.
  - The password and the ticket of the automatic sign-on.
  - The characters that you type in a VT session. The program does not
    know which ones are a password.
- A trace can contain other private data. Read a trace before you send it
  to a different person.

## Technical details

### Design

`tls` is a library without MFC. Nothing in `core` uses it.

| Class | Function |
| --- | --- |
| `TlsLink` | Inherits from `Link` and has a different `Link` for the bytes. A session does not know that TLS is there |
| `StartTls` | The Telnet option START_TLS. It ignores all other data from the host before TLS |
| `TlsEngine` | The base class of the code that does TLS. It gets bytes and gives bytes |
| `WindowsEngine` | The TLS of Windows (SChannel) |
| `MbedTlsEngine` | The TLS of mbedTLS |

`TlsLink` is open only after the check of the certificate. Thus a session
cannot send data to an incorrect host. After a problem with the
certificate or the settings, it does not connect again automatically.

`TlsLink::session()` gives the data to continue a session, and
`TlsLink::resume()` uses it in a new connection. Only the
[FTP client](transfer-ftp-details.md#tls) does this. The program does not write this data to
a file.

### The TLS library

| Condition | Library |
| --- | --- |
| Windows 7 or later, and no certificates in files | Windows |
| A certificate in a file, or an issuer file | mbedTLS |
| An earlier version of Windows | mbedTLS |

The TLS of Windows can use the private keys on smart cards, and it follows
the rules of the administrator. Windows versions before Windows 7 do not
have TLS 1.2.

The project uses mbedTLS 4.1, which gets corrections until 2029. The older
version 3.6 gets them only until March 2027. To change the version, change
`third_party/mbedtls/CMakeLists.txt`.

### Checks

The two libraries examine the same properties: the dates, the name of the
host, the chain to an issuer that Windows trusts, and the methods of the
signature. The name check uses the host name of the profile. Do not use an
IP address in the profile, because most certificates contain only names.

### Limits

- The program does not ask the issuer if it canceled a certificate.
- mbedTLS has no TLS 1.0 or 1.1, and no RSA key exchange. The setting for
  old versions changes only the TLS of Windows.
- mbedTLS cannot use certificates in the Windows store or on smart cards.
- START_TLS follows the last public draft, `draft-altman-telnet-starttls`.
  It is not a standard, but hosts use it.
- Windows 95 without Internet Explorer 3.02 or later has no random
  numbers for TLS. The program then shows an error.

### Tests

`tls/tests` has a TLS host in the same program, with its own issuer. The
tests use each library with these certificates: correct, too old, for a
later time, for a different host, without a known issuer, and accepted by
the user. They also test certificates of the user, START_TLS, a host
that refuses TLS, and 1 MB of data.

The tests pass on Linux and in Wine. These tests are not done:

- Windows itself. This includes TLS 1.3 from Windows, because Wine gives
  only TLS 1.2.
- A real smart card.
- A Kerberos ticket from a real domain. The tests examine the bytes that
  the host gets, with a ticket from the test.
- A z/OS host and an IBM i host.

### Measurements

The start of a connection and the speed of the data, with the client and
the host on one computer. Each result includes the time of the host.

| Build | Library | Start | Data |
| --- | --- | --- | --- |
| Linux | mbedTLS, TLS 1.3 | 7 ms | 194 MB/s |
| `win7-x64` in Wine | mbedTLS, TLS 1.3 | 50 ms | 163 MB/s |
| `win7-x64` in Wine | Windows, TLS 1.2 | 2 ms | 180 MB/s |
| `win32-picolibc` in Wine | mbedTLS, TLS 1.3 | 58 ms | 114 MB/s |
| `win32-picolibc` in Wine | Windows, TLS 1.2 | 6 ms | 116 MB/s |

In Wine, mbedTLS needs most of its start time to read the issuers of
Windows. TLS makes the program approximately 420 KB larger. To measure
again:

    cmake --build --preset linux --target tls_bench
    build/linux/tls/tls_bench
