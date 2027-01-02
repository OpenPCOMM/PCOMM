OpenPCOMM connects your computer to 3270, 5250 and VT hosts. It uses your
profiles from IBM Personal Communications.

Version 1.0.1 corrects errors of version 1.0. Install it if you use version 1.0.
Most of these errors let unusual data from a host stop or freeze the program:

- **VT:** graphics with very large coordinates or with drawings that repeat each
  other froze the session. Many pictures used all of the memory.
- **3270 and 5250:** some screens, print jobs, images and file transfers stopped
  or froze the program.
- **Macros:** a macro file without a closing bracket stopped the program. It now
  tells you the line with the error.
- **Keyboard:** the cursor is at its correct place after an error in Arabic or
  Hebrew text, and after a key that moves by a word.

- [Install the program](https://github.com/OpenPCOMM/PCOMM/blob/main/docs/install.md)
- [Compare it with IBM Personal Communications](https://github.com/OpenPCOMM/PCOMM/blob/main/docs/comparison.md)

Our tests used test hosts, emulated computers and Wine, not production hosts. Try
your own work before you depend on the program.

The files have no signature, so Windows and macOS show a warning the first
time.

