# Print jobs of a host

A printer session is a printer for the host. Host programs send their reports
to it, and OpenPCOMM prints them on a printer of Windows, or writes a PDF file
or a text file.

## Start a printer session

1. Make a new session.
2. Select the host type `IBM mainframe, 3270 printer`.
3. Give the host name in `Link Parameters`.
4. Give the name of the printer LU in `Session Parameters`. Ask your host
   administrator for it. Some hosts also accept a printer without a name.
5. Select the output in `File > Printer Setup`.
6. Save the session.

The window shows the name of the printer, its state, and the number of jobs
and pages that printed. Keep the window open. You can minimize it.

If Windows cannot print a job, the program tells you the problem. Correct the
problem and select `Retry`. The program keeps the job until then.

## The size of the page

The host selects the size of a page, usually 66 lines with 132 characters. The
program makes the text smaller if the paper is too small. For a wide report,
select `Landscape` in `File > Printer Control > Text`.

## If the result is not correct

| Problem | Change in `Session Parameters` |
| --- | --- |
| Empty lines are missing | Remove the mark from `Do not print lines without data` |
| There is an empty page before each job | Put the mark at `Ignore a form feed at the start of a job` |
| A report comes as many small jobs | Set a time in `Join jobs with a shorter pause` |
| A job prints only when you disconnect | Set a time in `End a job after a pause` |

[Host print details](host-printing-details.md) has the technical information.
