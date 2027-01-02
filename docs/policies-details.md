# Details of the policies

OpenPCOMM reads the policies one time, when it starts.

## Windows

The policies are in the registry, in `Software\Policies\OpenPCOMM`. The
program reads `HKEY_CURRENT_USER` and then `HKEY_LOCAL_MACHINE`. If both have
the same value, the one of the computer has priority. Users without
administrator rights cannot change these keys on Windows 2000 and later.

| Key | Values |
| --- | --- |
| `Locked` | The name of a lock, with the DWORD value 1. The value 0 does not lock the function |
| `Program` | `Folder`: the folder of the profiles |
| `Profile\SECTION` | Settings for the section `[SECTION]` of each profile, as texts |

For example, these commands permit only secure 3270 connections and lock the
file transfer:

    reg add HKLM\Software\Policies\OpenPCOMM\Profile\Telnet3270 /v Security /d Y
    reg add HKLM\Software\Policies\OpenPCOMM\Locked /v Transfer /t REG_DWORD /d 1

## macOS and Linux

The policies are in a file. Make sure that only an administrator can write it.

| System | File |
| --- | --- |
| Linux | `/etc/openpcomm/policies.ini` |
| macOS | `/Library/Application Support/OpenPCOMM/policies.ini` |

The file has the same names as the registry. A section for the profiles has the
name `Profile.SECTION`:

    [Locked]
    Transfer=1

    [Program]
    Folder=/srv/hosts

    [Profile.Telnet3270]
    Security=Y

The DOS program, the web page and the program for the classic Mac OS do not
have policies.

## Locks

| Name | Effect |
| --- | --- |
| `Profiles` | The user cannot make, open or save a profile, and cannot select the folder of the profiles. The session manager can still start the profiles in the folder. |
| `Connection` | The user cannot change the parameters and the security of the connection. |
| `Certificates` | The program does not ask the user to permit a certificate that has a problem. The connection ends. |
| `Appearance` | The user cannot change the font, the colors, the language, the cursor, the toolbar and the status bar. |
| `Keyboard` | The user cannot change the functions of the keys and the popup keypad. |
| `Mouse` | The user cannot change the functions of the mouse and the hotspots. |
| `Toolbar` | The user cannot change the buttons of the toolbar. |
| `Copy` | The user cannot copy or cut text of the screen. |
| `Paste` | The user cannot paste text into the screen. |
| `EditSettings` | The user cannot change the options for copy and paste. |
| `Transfer` | The user, a macro, the host and other programs cannot transfer files. |
| `TransferSettings` | The user cannot change the transfer types and the settings of the file transfer. |
| `RecordMacros` | The user cannot record or change a macro. |
| `PlayMacros` | The user cannot play a macro or a script. |
| `Print` | The user cannot print the screen. Jobs of the host still print. |
| `PrinterSettings` | The user cannot change the printer and the page. |
| `Programs` | The user cannot change the selection that permits other programs to use the session. |
| `Trace` | The user cannot write the data of the connection to a file. |

A lock has an effect on the menu, the toolbar, the keys and the hotspots. With
`Transfer` and `PlayMacros`, the program also refuses the requests of other
programs.

## Settings for all profiles

The program changes the settings when it opens a profile and before each
connection. All values of a `.ws` file can be policies. These are useful:

| Section | Setting | Effect |
| --- | --- | --- |
| `Telnet3270`, `Telnet5250`, `TelnetVT` | `Security=Y` | The connection uses TLS |
| `OpenPCOMM` | `TLSOldVersions=N` | The connection does not use TLS 1.0 and 1.1 |
| `OpenPCOMM` | `PermitPrograms=N` | Other programs cannot use the session |
| `OpenPCOMM` | `SaveOnExit=N` | The program asks before it saves a change |

The policies cannot change the type of a session. If a user saves a profile, the
file gets the values of the policies.

A policy for the font, the colors or the keys does not stop the user from a
change while the session operates. Use the related lock also.

## Limits

- `Security` has no effect on [SNA connections](sna.md), because SNA has no
  security. To prevent SNA connections, lock `Connection` and `Profiles`, and
  give the users a folder of profiles that they cannot write.
- A user can start a profile from a different folder with a double click. The
  policies also apply to this profile.
- A policy controls OpenPCOMM only. A user who can install a different emulator
  does not have these limits.

## For programmers

`core/src/policies.cpp` has the names of the locks, and
`app/src/policies.cpp` connects each lock with its commands. A new lock also
needs an entry in `policies/openpcomm.admx` and in its texts. A test compares the names.
