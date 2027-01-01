# Copy and paste

You can copy a part of the screen, move text between input fields, and send
a table from the screen to a spreadsheet.

## Mark a block

- Press the left mouse button, then move the mouse. A frame shows the block.
- Or press Shift and an arrow key. The block starts at the cursor.
- To move the frame, drag it with the mouse, or press Ctrl and an arrow key.
- To remove the frame, click the screen.

In a VT session, some host programs use the mouse. Then press Shift before
you mark a block.

## The Edit menu

| Item | Function |
| --- | --- |
| Undo | Cancel the last edit function. It is not available after the host sends data |
| Cut | Copy the block, then erase its input fields |
| Copy | Copy the block. Without a block, copy the full screen |
| Copy Append | Add the block to the text on the clipboard |
| Paste | Type the text of the clipboard |
| Paste Next | Type the part that the last paste did not use, for example on the next page |
| Clear | Erase the input fields in the block |
| Copy Link | Copy the block for Paste Link in a different program. That program shows the changes on the screen. Only on Windows |
| Unmark, Select All | Remove the frame, or mark the full screen |
| Options | Change how copy and paste operate |

Copied text does not include hidden text, for example a password.

## Paste

The text starts at the cursor. If a block is marked, the text goes into the
block. `Options` has two methods for a 3270 or 5250 session:

- Keep the columns. Each line starts below the one before. Characters for a
  protected position are lost, or the paste stops there.
- Go from field to field. Use this method for cells from a spreadsheet.

In a VT session, the program types the text. Each new line is the Enter key.

## Spreadsheets

A marked block becomes cells. The program finds the columns and removes the
lines of a table. Amounts such as `$1,200.00` become numbers. To copy only
text, clear `Divide a block into cells for a spreadsheet` in the options.

[Edit details](edit-details.md) has the rules and the profile keys.
