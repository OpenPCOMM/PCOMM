# Transfer data with IBM i

A 5250 session can copy the rows of a table to a file on your computer, and send
the rows of a file to a table. A table is a database file of the IBM i system.

## Receive data

1. Select `Transfer > Receive File From Host`.
2. Type the host, the name of its database and your user ID. Usually the
   database has the name of the system. The host command `WRKRDBDIRE` shows it:
   it is the entry with the location `*LOCAL`.
3. Type the table, for example `MYLIB/CUSTOMERS`. For a different member, type
   `MYLIB/CUSTOMERS(MAY)`.
4. Select the file on your computer and its type.
5. Select `Receive`, and type your password. The program does not save it.

To get only a part of the table, use these fields:

| Field | Example |
| --- | --- |
| `Columns` | `NAME, CITY` |
| `Where` | `CITY = 'BERLIN' AND BALANCE > 100` |
| `Order by` | `NAME` |
| `Most rows` | `500` |

You can also type a complete SQL statement.

## Send data

1. Select `Transfer > Send File To Host`.
2. Fill in the host, the database, your user ID, the file and the table.
3. Select what the program does with the rows: it adds them, it replaces all
   rows of the table, or it makes a new table from the file.
4. Select `Send`, and type your password.

If the first row of the file has names, they select the columns of the table.

If an error occurs, the rows before the error stay in the table. `Replace`
deletes the old rows first, and you cannot undo this.

## Types of files

| Type | Receive | Send |
| --- | --- | --- |
| CSV | Yes | Yes |
| Excel workbook | Yes | No. Save it as a CSV file first |
| Text with tabs | Yes | Yes |
| Text with fixed columns | Yes | Yes, to a table that exists |
| DIF | Yes | Yes |

## Use the same settings again

`Save Request` writes the settings to a file, without the password. `Open Request`
gets them the next time.

## Security

Use `TLS`. Without it, other computers on the network can read your password and
the data. Some systems do not have TLS for the database. Speak to the
administrator of the system.

[Data transfer details](transfer-data-details.md) has the technical information.
