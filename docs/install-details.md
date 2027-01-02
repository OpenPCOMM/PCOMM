# Details of the setup program

`openpcomm-setup.exe` has the 64-bit and the 32-bit program. It installs the
64-bit program on 64-bit Windows 7 and later, and on Windows 11 for ARM. It
installs the 32-bit program on all other versions.

## Options

| Option | Function |
| --- | --- |
| `/S` | Install without windows and questions |
| `/AllUsers` | Install for all users. This needs an administrator |
| `/CurrentUser` | Install for this user only |
| `/COMPONENTS=list` | Install only these components. Put a comma between the names |
| `/D=folder` | Install into this folder |

Use capital letters for `/S` and `/D`. `/D` must be the
last option, and its folder cannot have quotation marks, also if it contains
spaces:

    openpcomm-setup.exe /S /COMPONENTS=dlls /D=C:\Program Files\Emulator

Without `/AllUsers` and `/CurrentUser`, an administrator installs for all users.
If this administrator has an installation for one user only, the setup program
upgrades that installation.

To wait for the end of the setup program in a command file, use `start /wait`.

## Components

| Name | Component | Default |
| --- | --- | --- |
| | The program and its licenses. They are always installed | |
| `dlls` | The DLLs for [other programs](interfaces.md) | Yes |
| `printers` | The [printer definition files](printer-definition-details.md) | Yes |
| `filetype` | Open `.ws` files with OpenPCOMM | Yes |
| `startmenu` | The shortcut in the Start menu | Yes |
| `desktop` | The shortcut on the desktop | No |
| `programming` | The header files, libraries and examples for programmers | No |
| `policies` | The Group Policy templates for [administrators](policies.md) | No |

`/COMPONENTS=` without a name installs only the program. Without the option, an
upgrade uses the components of the last installation.

On 64-bit Windows, the component `dlls` puts the 64-bit DLLs into the folder of
the program, and the 32-bit DLLs into `dll32`. The setup program does not change
the variable `PATH`.

## Exit codes

| Code | Cause |
| --- | --- |
| 0 | The installation is complete |
| 1 | The user canceled the installation |
| 2 | The setup program cannot write a file |
| 3 | An option is not correct, or `/AllUsers` does not have the permissions |
| 4 | A program uses a file of the installation. Close it, then try again |

## Upgrade

The setup program first tests if a program uses the files of the installation.
Then it starts the uninstaller of the old version, and installs the new files.
Thus files that the new version does not have do not stay on the computer.

The uninstaller deletes only the files that the setup program installed. It
keeps all other files in the folder, for example your profiles. If you change a
printer definition file, use a copy of it in a different folder, because an
upgrade replaces the original file.

## Uninstaller

`uninstall.exe` is in the folder of the program. It accepts `/S`, `/AllUsers` and
`/CurrentUser`. The list of programs of Windows has the correct command in the
value `QuietUninstallString`.

The uninstaller removes the [automation objects](interfaces-details.md) of the
user who starts it. If other users started OpenPCOMM, their registry keeps the
names of the objects. These names do not prevent a new installation.

## Registry

`HKLM` is for an installation for all users, and `HKCU` for one user.

| Key | Contents |
| --- | --- |
| `Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenPCOMM` | The version, the folder and the components |
| `Software\OpenPCOMM\Program` | The path of the program, for the DLLs |
| `Software\Classes\.ws` | The type of the profiles. `OpenPCOMM.Before` keeps the type from before the installation, and the uninstaller restores it |
| `Software\Classes\OpenPCOMM.Profile` | The command that opens a profile |

The settings of each user are in `HKCU\Software\OpenPCOMM\OpenPCOMM`. The setup
program does not read or change them.

## Limits

- The tests use Wine as 32-bit and 64-bit Windows. There was no test on a real
  computer with Windows 95, 98, ME, NT, 2000 or XP.
- The setup program uses the language of Windows. If the characters of Windows
  cannot show that language, it uses English.
