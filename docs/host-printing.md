# Print jobs of a host

A printer session is a printer for the host. Host programs send their reports
to it, and OpenPCOMM prints them on a printer of Windows, or writes a PDF file
or a text file.

## Start a printer session

1. Make a new session.
2. Select the host type `IBM mainframe, 3270 printer` or `IBM i, 5250
   printer`.
3. Give the host name in `Link Parameters`.
4. Give the name of the printer in `Session Parameters`. For a mainframe, this
   is the LU name. For IBM i, it is the device name. Ask your host
   administrator for it. Some hosts also accept a printer without a name.
5. Select the output in `File > Printer Setup`.
6. Save the session.

The window shows the name of the printer, its state, and the number of jobs
and pages that printed. Keep the window open. You can minimize it.

If Windows cannot print a job, the program tells you the problem. Correct the
problem and select `Retry`. The program keeps the job until then.

## The size of the page

The host selects the size of a page, usually 66 lines with 132 characters. The
program makes the text smaller if the paper is too small. A wide report prints
on landscape paper. To prevent this, remove the mark from `Print wide jobs on
landscape paper` in `Session Parameters`.

## Host Print Transform

IBM i can make the data for the model of your printer. Then the program sends
this data to the printer without a change. The pages can have the fonts, the
paper drawers and the barcodes of the printer.

1. Put the mark at `The host makes the data for the model of your printer`.
2. Select the model. `*HP4` is correct for most laser printers with PCL.
3. Select a printer in `File > Printer Setup`. A PDF file is not possible.

Do not use this function if your printer knows only the language of its Windows
driver.

## Start the printer with a display session

A display session can start its printer session for you.

1. Make the printer session and save it. For a mainframe, you can leave its
   name empty. Then the host selects the printer that belongs to the display.
2. Open the display session and select `Configure` in the menu
   `Communication`.
3. Select the printer session in `Session Parameters`, and save the display
   session.

The printer session starts when the display connects. It closes with the
display session. To keep it open, remove the mark from `Close the printer
session with this session`.

The host program selects the printer. A report does not always go to the
printer of your display.

## If the result is not correct

| Problem | Change in `Session Parameters` |
| --- | --- |
| Empty lines are missing | Remove the mark from `Do not print lines without data` |
| There is an empty page before each job | Put the mark at `Ignore a form feed at the start of a job` |
| A report comes as many small jobs | Set a time in `Join jobs with a shorter pause` |
| A job prints only when you disconnect | Set a time in `End a job after a pause` |

[Host print details](host-printing-details.md) has the technical information.
