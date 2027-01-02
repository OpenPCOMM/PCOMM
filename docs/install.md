# Install on Windows

One setup program installs OpenPCOMM on all versions of Windows from
Windows 95. It selects the correct program for your computer.

## Install

1. Get [`openpcomm-setup.exe`](https://github.com/OpenPCOMM/PCOMM/releases/tag/latest-build).
2. Start it. The file has no signature yet, so Windows can show a warning.
   Select `More info`, and then `Run anyway`.
3. Select the components that you want.
4. Select the folder, and then `Install`.

If you are an administrator, all users of the computer get the program. If you
are not, only you get it.

## Upgrade

Close OpenPCOMM, then start the new setup program. It keeps your profiles, your
settings and your selection of components.

## Remove

Remove OpenPCOMM in the list of programs of Windows. Your profiles and
settings stay on the computer.

## Install on many computers

An administrator can install the program without questions:

    openpcomm-setup.exe /S /AllUsers /COMPONENTS=dlls,startmenu

[Policies](policies.md) can lock functions and settings for the users.

[Details of the setup program](install-details.md) has all options, components
and exit codes.
