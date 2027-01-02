<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/OpenPCOMM/brand/main/logo/openpcomm-lockup-dark.svg">
    <img src="https://raw.githubusercontent.com/OpenPCOMM/brand/main/logo/openpcomm-lockup-light.svg" alt="OpenPCOMM" width="560">
  </picture>
</p>

OpenPCOMM is an open-source terminal emulator. It connects your computer to
IBM mainframes (3270), IBM i systems (5250), and Linux, UNIX and OpenVMS
hosts (VT). It does the daily work of IBM Personal Communications.

**[Download version 1.0.1](https://github.com/OpenPCOMM/PCOMM/releases/latest)** ·
**[Use it in your browser](docs/web.md)** ·
**[Visit the website](https://openpcomm.github.io)**

![A 3270 test screen in OpenPCOMM](https://raw.githubusercontent.com/OpenPCOMM/OpenPCOMM.github.io/main/assets/img/session-3270.png)

## What you can do

- **Keep your setup.** [Move from IBM Personal Communications](docs/comparison.md)
  with your profiles, macros and keyboard files.
- **Connect securely.** Use [TLS and certificates](docs/security.md).
- **Work your way.** Change [the keys](docs/keyboard.md), [the mouse](docs/mouse.md)
  and the toolbar. Record [macros](docs/macros.md) or write [scripts](docs/scripts.md).
- **Move data.** [Copy](docs/edit.md) tables to a spreadsheet. Transfer files with a
  [mainframe](docs/transfer.md), a [UNIX host](docs/transfer-vt.md) or an
  [FTP server](docs/transfer-ftp.md), and [tables with IBM i](docs/transfer-data.md).
- **Print.** Print [screens](docs/printing.md) and [host reports](docs/host-printing.md),
  or save them as PDF files.
- **Connect your programs.** On Windows, [other programs](docs/interfaces.md) can
  control a session.
- **Connect without Telnet.** A session can use [SNA](docs/sna.md) directly.
  This has had no test with a production host yet.
- **See graphics and languages.** Show [charts and pictures](docs/graphics.md) from
  the host, and [Chinese, Japanese, Korean, Arabic and Hebrew](docs/languages.md)
  text. The menus are available in seven languages.

## Where it operates

| System | Hosts |
| --- | --- |
| Windows 95 and later | 3270, 5250 and VT |
| macOS 11 and later, and 64-bit Linux | 3270, 5250 and VT |
| Mac OS X 10.4 and 10.5, and classic Mac OS | 3270, 5250 and VT. No test on a real Mac yet |
| [DOS](docs/dos.md) | 3270 and 5250, without TLS |
| [Web browser](docs/web.md) | 3270 and 5250, with a small [gateway](https://github.com/OpenPCOMM/gateway) on your computer |

Some functions operate only on Windows. The guide for each function tells
the limits.

## Status

Version 1.0.1 corrects errors of version 1.0, the first release. Our tests used
test hosts, emulated computers and Wine. It still needs tests on real Windows
computers and with production hosts, so try your own work before you depend on
it. The files have no signature yet, so Windows and macOS show a warning the
first time.

The [latest build](https://github.com/OpenPCOMM/PCOMM/releases/tag/latest-build)
has the newest changes, and it can have errors.

## Learn more

| You want to | Read |
| --- | --- |
| Start | [Install on Windows](docs/install.md), [Use the session window](docs/session-window.md) |
| Change from the IBM program | [Move from IBM Personal Communications](docs/comparison.md) |
| Use a keyboard only, a screen reader or a high contrast | [Accessibility](docs/accessibility.md) |
| Manage many computers | [Lock functions and settings](docs/policies.md) |
| Work on the program | [Build and test](docs/building.md), [Make a release](docs/release.md), [Roadmap](docs/roadmap.md) |

- [Contribute](CONTRIBUTING.md)
- [Report a problem](https://github.com/OpenPCOMM/PCOMM/issues). Issues are
  public, so remove private host data first.

## License

OpenPCOMM is available under the [AGPL-3.0-only](LICENSE) license. A
[commercial license](COMMERCIAL.md) is also available. Your own programs can
[use the interface DLLs](INTERFACE-EXCEPTION.md) under terms of your choice.

OpenPCOMM is not an IBM product. IBM and Personal Communications are
trademarks of International Business Machines Corporation.
