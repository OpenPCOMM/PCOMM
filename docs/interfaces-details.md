# Details of the programming interfaces

This page is for programmers. The user page is
[Programs that control a session](interfaces.md).

The names, the numbers and the layouts come from the public manuals
[Emulator Programming](https://public.dhe.ibm.com/software/network/pcomm/publications/pcomm_55/pcep.pdf)
and *Host Access Class Library*. Refer to these manuals for each function. This page
has only the parts that are different.

## Files

| File | Interface | Header |
| --- | --- | --- |
| `pcshll32.dll` | EHLLAPI, the enhanced functions | `hapi_c.h` |
| `ehlapi32.dll` | EHLLAPI, the standard functions | `ehlapi32.h` |
| `whlapi32.dll` | WinHLLAPI | `whllapi.h` |
| `pcsapi32.dll` | PCSAPI | `pcsapi.h` |
| `pcseclvc.dll` | The C++ host access classes | `eclall.hpp` |
| `pcssrp32.dll` | SRPI | `uuccprb.h` |
| `pcscal32.lib` | The import library for EHLLAPI, PCSAPI and SRPI | |

The headers are in `api/sdk` and an example is in `api/examples`. We wrote the
headers from the manuals. The automation objects and DDE are in
`openpcomm.exe`.

## How a request goes to the emulator

`openpcomm.exe` has a hidden window. A DLL writes a request into shared memory
and sends a message to this window. When the message returns, the answer is in
the same memory. This operates on each version of Windows, and between 32-bit
and 64-bit programs.

| Class in `api` | Function |
| --- | --- |
| `SessionService` | Answers the requests, and knows which program uses which session |
| `ApiClient` | The requests as functions, in the process of the program |
| `Hllapi` | The functions of EHLLAPI |
| `HostLink` and the classes near it | The common functions of the automation objects and the C++ classes |
| `DdeTopic` | One DDE conversation |
| `OnWindows` | Adds the functions of Windows to the other classes |

No function in the emulator waits. A DLL that waits for an event asks again
each 20 ms. `api/api_bench` measures the requests. In January 2027, a request
for a screen of 24x80 positions with 96 fields used 0.09 ms, thus a program
that waits uses less than 1 percent of one processor.

If a program stops without an answer to the emulator, the emulator releases
its sessions after one second.

## EHLLAPI and WinHLLAPI

- A 64-bit program has pointers with 8 bytes. The structures of the headers
  have the correct layout.
- `TIME(n)` in a transfer command is in seconds.
- Programs cannot start a transfer in a 5250 or VT session.
- The manual does not give the number of the function in the DLL. If a program
  loads a function with its number, it can fail.

## Automation objects

The classes are `PCOMM.autECLConnList`, `autECLConnMgr`, `autECLOIA`, `autECLPS`,
`autECLScreenDesc`, `autECLScreenReco`, `autECLSession`, `autECLWinMetrics` and
`autECLXfer`. [Script details](scripts-details.md) has their members.
`app/res/automation.idl` has the type library. The program `script-idl` makes this
file from the objects, and a test compares the two.

The emulator writes the classes to the registry of the user at each start. It
changes nothing for the other users.

- The manual does not give the types of the parameters of the events. We use
  numbers and Booleans with `ByVal`.
- On Windows 95, the objects need DCOM95 from Microsoft.
- The objects for page setup and printer setup of newer manuals are not
  available.

## C++ classes

Compile the source again. A program that was compiled for the DLL of IBM does
not start, because each C++ compiler gives different names to the functions.
The classes operate with C++98 and later.

- `RegisterUpdateEvent` and `ECLUpdateNotify`, which the manual calls old, are
  not available.
- `WaitForString` and the functions near it use the full screen if you give no
  row and no column.
- `GetFirst` gives the first field that starts on the screen. A field that
  continues from the end to the start of the screen is the last one.
- If a profile name has no folder, the profile is in the folder of the emulator.
- The planes for double-byte characters and for grid lines contain zeros.
  Step 12 of the [roadmap](roadmap.md) adds these characters.

## DDE

The application is `IBM327032` or `IBM525032`, and `IBM3270` or `IBM5250` for programs
that were made for 16-bit Windows.

| Topic | Function |
| --- | --- |
| `System` | The list of the sessions, and the formats |
| `SessionA` | The screen, the keys, the window and file transfer. Only one program can use it |
| `SessA_NAME` | The links of `SessionA`. Many programs can use it. `NAME` is a text of the program |
| `LUA_NAME` | Structured fields of a 3270 session. `LU` is a part of the name, and `A` is the session |
| `3270MenuSA`, `5250MenuSA` | The menu of the window. Only one program can use it |

The program uses the DDE messages and not the library DDEML, because DDEML
cannot return the error codes of the manual. A client can use DDEML.

- The data of a structure starts directly after the header of 4 bytes.
- Positions start at 0. Hidden characters are blank.
- The link `KEYS` gives the names of `SENDKEY`, because the manual does not
  show its data.
- A program can change only the menus that it made.
- OpenPCOMM does not ask a menu server for a menu (`3270MenuX`).

Paste Link uses a different application name. Refer to
[edit details](edit-details.md).

## SRPI

The DLL examines a request and returns the error codes of the manual. But it
cannot send a request to the host: the public manuals do not describe the data
between the emulator and the host program. Thus, a correct request returns
`UERERRT1START` (X'01000402'), which means that the host program is not
started. A program that can also operate without the host program continues.

The numbers of the structure `UERCPRB` have 2 bytes, as in the table of the
manual. We did not find a public header for 32-bit programs that confirms this.

## Tests

`api/api_tests` has the tests without Windows. They use the numbers of the manual
and a host in the same program.

`tools/interface-smoke.sh build/win7-x64` tests the DLLs, the classes, the DDE messages
and the automation objects with the program in Wine. CI does this for 32 and 64
bits.

We also compiled the samples of the manuals outside this project. The sample
program for EHLLAPI operates without changes. All 100 C++ samples compile
without changes, and 96 operate. The other 4 wait for a user for one minute,
and we did not start them.

These tests are not done:

- Real Windows, a real mainframe and a real IBM i.
- Office and other programs of other companies.
- A Microsoft compiler with the headers.
