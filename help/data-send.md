<!-- dialog: IDD_DATA_SEND -->
# Send Data To IBM i

This window sends a file of your computer to a table on IBM i.

- `Host`, `Port` and `TLS`: the connection with the database server. The usual port is 448 with TLS, or 446 without it.
- `Database`: an empty field uses the database of the system.
- `User ID`: the program asks for the password.
- `File`, `Type`, `Code page`, `Separator` and `Decimal`: the file and its format.
- `Column names in the first row`: the names select the columns of the table.
- `Table`: the library and the file, for example MYLIB/FILE. You can add a member.
- `Rows`: add the rows to the table, or replace all rows.
- `Open Request` and `Save Request` keep these values in a file. The file does not have the password.
