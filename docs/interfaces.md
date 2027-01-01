# Programs that control a session

Other programs on your computer can read a session, type in it and transfer
files. Programs and scripts that were made for IBM Personal Communications
can also use OpenPCOMM, only on Windows.

| You have | Use |
| --- | --- |
| A program that uses EHLLAPI, WinHLLAPI or PCSAPI | The DLLs that come with OpenPCOMM |
| A macro in Excel or Word, or a VBScript file | The automation objects |
| A program or a spreadsheet that uses DDE | The same application and topic names |
| The source of a program in C++ | The host access classes. Compile the program again |

## Prepare OpenPCOMM

1. Get the [Windows package](https://github.com/OpenPCOMM/PCOMM/releases/tag/latest-build).
   Keep its DLLs in the folder of `openpcomm.exe`.
2. Start OpenPCOMM one time. Then the other programs can find it.
3. If your program needs a DLL in its own folder, copy the DLL to that folder.

A 32-bit program needs the 32-bit DLLs, and a 64-bit program needs the 64-bit
DLLs. They all operate with each version of OpenPCOMM for Windows. To use the
automation objects from a 32-bit and from a 64-bit program, you do not need two
versions of OpenPCOMM.

## Use an automation object

This VBScript file types a command in the session A:

```vb
Set space = CreateObject("PCOMM.autECLPS")
space.SetConnectionByName "A"
space.SendKeys "TIME[enter]"
```

## Write your own program

The directory `programming` of the package has the header files, the import
libraries and examples. Your program can have
[a license of your choice](../INTERFACE-EXCEPTION.md).

## Protect a session

A program can read all that you can see in the session. To prevent this, clear
`File > Permit Other Programs`. Then save the session.

[Details of the programming interfaces](interfaces-details.md) has the files,
the functions and the limits. You can also write [scripts](scripts.md) in the
emulator.
