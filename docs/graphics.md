# Host graphics

Some host programs show charts and pictures. OpenPCOMM shows them behind the
text of the screen.

| Host | Graphics |
| --- | --- |
| Mainframe (3270) | Charts and drawings of programs with GDDM, and symbols that the host loads |
| Linux, UNIX and OpenVMS (VT) | Sixel and ReGIS pictures. Select the terminal `VT340` in the session parameters |

You do not need a setup. The host asks the session for its functions, and then
it sends the graphics.

To stop the graphics of a mainframe, open `Communication > Configure`, then the
session parameters. Remove the mark from `Permit graphics and symbols from the
host`.

## Print a picture

`File > Print Screen` prints the text and the graphics. To print the colors,
select them in the page setup. `File > Print Graphics` prints the screen as you
see it. Refer to [Print](printing.md).

## Limits

- You cannot send the position of the graphics cursor to a mainframe.
- The DOS program does not show graphics.
- No test used a real mainframe.

Technical information is in [Graphics details](graphics-details.md).
