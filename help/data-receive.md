<!-- dialog: IDD_DATA_RECEIVE -->
# Receive Data From IBM i

This window writes the rows of a table on IBM i to a file of your computer.

- `Host`, `Port` and `TLS`: the connection with the database server. The usual port is 448 with TLS, or 446 without it.
- `Database`: an empty field uses the database of the system.
- `User ID`: the program asks for the password.
- `Table`: the library and the file, for example MYLIB/FILE. You can add a member.
- `Columns`: the names with commas. An empty field gets all columns.
- `Where`: a condition in SQL, for example CITY = 'ROME'.
- `Order by`: the columns that sort the rows.
- `Most rows`: 0 gets all rows.
- `Use this SQL statement`: type the full SELECT statement yourself.
- `CCSID of columns with the CCSID 65535`: these columns have no code page. Type the one that gives correct text, for example 37.
- `File`, `Type`, `Code page`, `Separator` and `Decimal`: the file and its format.
- `Column names in the first row`: the first row of the file has the names.
- `Open Request` and `Save Request` keep these values in a file. The file does not have the password.
