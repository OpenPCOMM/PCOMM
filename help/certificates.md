<!-- dialog: IDD_CERTIFICATES -->
# Certificates

## Your certificate

Some hosts ask for a certificate of the user.

- `Certificate`: a certificate from the store of Windows. Automatic selects one that the host accepts.
- `PEM file`: a file with your certificate and its private key.

## Certificate of the host

The certificate shows that you are connected to the correct host. The computer must trust its issuer.

- `Issuer file`: a PEM file with more issuers that you trust. Get it from the administrator of the host.
- `Always trusted`: the certificate that you accepted before, although it had a problem.
- `Forget`: the program asks again at the next connection.

- `Permit old versions of TLS. They are not safe.`: use this only if an old host does not connect without it.
