# Print

You can print on each printer of Windows, and you can write a PDF file or a
text file.

## Print the screen

| Menu item | What prints |
| --- | --- |
| `File > Print Screen` | The text of the screen. If you marked a block, only the block prints |
| `File > Print Graphics` | A picture of the screen |
| `File > Print Collection` | Screens that you collected |

To print more than one screen in one job:

1. Select `File > Print Collection > Add This Screen` for each screen.
2. Select `File > Print Collection > Print All`.

`Screens on one page` in the page setup puts up to eight screens on one page.

## Select the printer or the file

`File > Printer Setup` selects a printer, a PDF file or a text file. If you
give no name for the file, the program asks for it each time. If the file
exists, the next job gets a different name, for example `report-2.pdf`. A text
file can also get all jobs, one after the other.

## Use a printer without a good driver

Some printers have no driver for your Windows, or their driver prints slowly.
This is frequent for matrix printers with continuous forms. A printer definition file
tells the program which codes the printer uses. Then the program sends these
codes directly to the printer.

1. Select the printer in `File > Printer Setup`.
2. Select a file for `Printer definition file`. The program comes with these
   files in the folder `printers`:

   | File | Printers |
   | --- | --- |
   | `pcl5.def` | Laser printers with HP PCL 5 |
   | `escp2.def` | 24-pin printers with Epson ESC/P 2 |

You can also use a file that you have from IBM Personal Communications or from
Host On-Demand. It must be the text file, which usually has the extension
`.pdf`. A compiled file, with the extension `.pdt`, does not operate.

## Change the page

`File > Printer Control > Text` changes the font, the margins and the number of
characters and lines. An empty field is automatic: the text then gets the best
size for the paper.

`File > Printer Control > Graphics` changes the size of a picture. It also
selects if the black background prints as white paper.

Save the session to keep these settings.

## Print the jobs of a host

A host can send reports to a printer session. Refer to
[Print jobs of a host](host-printing.md).

[Print details](printing-details.md) and
[printer definition details](printer-definition-details.md) have the technical
information.
