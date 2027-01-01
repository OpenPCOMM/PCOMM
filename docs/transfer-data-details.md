# Data transfer details

This page is for developers. It tells how the transfer of tables operates. The
user page is [Transfer data with IBM i](transfer-data.md).

## Parts

The library `sql` has no MFC. No part waits: the owner calls `run()` again and again.

| Part | Function |
| --- | --- |
| `DdmWriter`, `DdmReader` | The messages of DDM: segments, chains and parameters |
| `DrdaCursor`, `DrdaRows`, `DrdaParameters` | The values of the columns as bytes |
| `Database` | A connection that does statements. `QueryListener` gets the rows |
| `TableWriter`, `TableReader` | The base classes for the types of files |
| `ColumnFinder` | Finds the types of the columns from the values of a file |
| `DataRequest` | The settings. It makes the statements |
| `DataTransfer` | The base class of the two directions |
| `DataJob` in `app` | Shows a `DataTransfer` as a `TransferJob`, with its own connection |
| `DataDialog` in `app` | The base class of the two dialogs |

## Protocol

The program uses DRDA, the protocol between databases that The Open Group
published. IBM i has a server for it in the base system. Thus the host needs no more
software. The port is 448 with TLS and 446 without TLS.

1. `EXCSAT` and `ACCSEC` start the connection. `SECCHK` sends the user ID and the
   password, and `ACCRDB` opens the database. The password is readable without TLS.
2. Each statement needs a package on the host. At the first use, the
   program makes the package `OPENPCOMM` in the library `QGPL` with `BGNBND` and
   `ENDBND`. A user without the authority for `QGPL` can set `PackageLibrary` in a
   request file.
3. `PRPSQLSTT` and `OPNQRY` start a query. Each answer has a maximum of 16 blocks
   of 64 KB. `CNTQRY` asks for more.
4. `EXCSQLSTT` sends the rows, a maximum of 500 rows or 256 KB in one
   chain.

The package has no commitment control, because many tables have no
journal. Thus a row is permanent immediately.

For a member, the program makes an alias in `QTEMP`. The alias ends with the
connection.

## Values

- Text becomes UTF-8 from the CCSID of its column. Columns with CCSID 65535 use the
  CCSID of the dialog. 65535 gives hexadecimal digits.
- The program removes the spaces at the end of a column with a fixed length.
- Dates have the form `2027-01-31`, times `13:45:00`, and time stamps
  `2027-01-31 13:45:00.000000`.
- An empty value without quotation marks in a CSV file is `NULL` for numbers,
  dates and times.
- The program does not have LOB, DECFLOAT and XML columns, and it does not have
  EBCDIC with two bytes for a character. The message tells the user to use `CAST`.

## Request files

A request file has the section `[DataTransfer]`.

| Key | Value |
| --- | --- |
| `Host`, `Port` | The server |
| `Security` | `yes` for TLS, or `no` |
| `TrustedCertificate` | The fingerprint of a certificate that the user trusts |
| `Database`, `User`, `PackageLibrary` | The names for the server |
| `Table`, `Columns`, `Where`, `Order`, `MostRows` | The rows |
| `Statement` | A complete statement, in the place of these values |
| `BinaryCcsid` | The CCSID for columns with CCSID 65535 |
| `File`, `FileType` | The path, and `csv`, `tab`, `fixed`, `dif` or `xlsx` |
| `FileCodePage`, `Separator`, `DecimalPoint`, `ColumnNames` | The form of the text |
| `Action` | `add`, `replace` or `create` |

## Tests

`sql/sql_tests` has the tests. The expected bytes come from the public
specification of DRDA. `sql/tests/fake_server.h` is a server with EBCDIC text
and packed numbers.

The program also transferred data with Apache Derby 10.15, a real database with
DRDA. All types were correct. After a transfer in both directions, the tables had no
different rows. LibreOffice and openpyxl read the Excel and the DIF files.

| 75 000 rows, 8.8 MB, January 2027 | Time |
| --- | --- |
| Send a CSV file to a new table | 0.74 s |
| Receive it as a CSV file | 0.53 s |

The server was on the same computer, thus the network has no effect.

A test with a real IBM i is not done.
