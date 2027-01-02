| Computer | File |
| --- | --- |
| Windows 95 and later, with a [setup program](https://github.com/OpenPCOMM/PCOMM/blob/main/docs/install.md) | `openpcomm-setup.exe` |
| 64-bit Windows 7 and later, without a setup program | `openpcomm-windows-x64.zip` |
| 32-bit Windows 95 and later, without a setup program | `openpcomm-windows-x86.zip` |
| macOS 11 and later, Intel and Apple silicon | `openpcomm-macos.dmg` |
| Mac OS X 10.4 and 10.5, PowerPC and Intel (no test on a Mac yet) | `openpcomm-macosx.dmg` |
| Classic Mac OS, 68020 and later or PowerPC (no test on a Mac yet) | `openpcomm-macos-classic.bin` |
| 64-bit Linux, for example Debian 12 and Ubuntu 24.04 | `openpcomm-linux-x64.zip` |
| DOS with a 386 or later | `openpcomm-dos.zip` |
| Your own web server | `openpcomm-web.zip` |

The Windows files also have the DLLs for other programs that
[control a session](https://github.com/OpenPCOMM/PCOMM/blob/main/docs/interfaces.md).

On macOS, drag the program to Applications. If macOS does not open it, go to
`System Settings > Privacy & Security`, then select `Open Anyway`.

For the classic Mac OS, copy the `.bin` file to the Mac and open it with
StuffIt Expander. The program needs 12 MB of memory. Its licenses are in
`openpcomm-macos-classic-licenses.zip`.

To use OpenPCOMM in a browser on your computer, get the
[gateway](https://github.com/OpenPCOMM/gateway/releases/tag/latest-build).

`SHA256SUMS` has the checksums of the files. To make sure that GitHub built a
file from this source, use the GitHub command line program:

    gh attestation verify FILE --repo OpenPCOMM/PCOMM

The source is the commit of this release. `THIRD-PARTY.md` and the directory
`licenses` of each package have the licenses.
