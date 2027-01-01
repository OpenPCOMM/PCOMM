# Build and test

The project has eight parts. `core`, `link`, `tls`, `script` and `modem` are
libraries without MFC.
`app` is the program with windows, for Windows, macOS and Linux. `dos` is the DOS program, and `web` is the
web page. You build all parts on Linux.

## Run the tests

You need CMake 3.24 or later, Ninja and a C++20 compiler.

    cmake --preset linux
    cmake --build --preset linux
    ctest --preset linux

Use the preset `linux-asan` to also find memory errors. CI uses it.
[Tests and measurements](testing.md) tells how to add a test.

The first configuration downloads the source of mbedTLS and Lua, approximately
7 MB. To keep the file for other builds, set `OPENPCOMM_DOWNLOADS` to a
directory.

## Build the Windows program

1. Install the compiler and build MFC. This downloads approximately
   200 MB and uses approximately 600 MB of disk space.

       tools/setup-toolchain.sh ~/clang-retro
       export CLANG_RETRO=~/clang-retro

2. Build the program:

       cmake --preset win7-x64
       cmake --build --preset win7-x64

The program is `build/win7-x64/app/openpcomm.exe`.

| Preset | Operates on | Functions |
| --- | --- | --- |
| `win7-x64` | 64-bit Windows 7 and later | Unicode |
| `win32-picolibc` | 32-bit Windows 95 and later | ANSI |

The preset name is the name of the clang-retro configuration. To change a
target, change `CMakePresets.json`, `tools/setup-toolchain.sh` and the list
in `.github/workflows/build.yml`.

The 32-bit program uses `win32-picolibc` and not `win95-crtdll`, because
it then needs no C library from Windows.

## Build the program for Linux and macOS

MFC of clang-retro has a layer that gives the functions of Windows on other
systems. Thus the source of the program is the same.

1. Install the compiler and build MFC for the presets that you use:

       tools/setup-toolchain.sh ~/clang-retro linux-x64 macos11-arm64 macos11-x86_64
       export CLANG_RETRO=~/clang-retro

2. Build the program:

       cmake --preset linux-x64
       cmake --build --preset linux-x64

| Preset | Operates on |
| --- | --- |
| `linux-x64` | 64-bit Linux with X11 or Wayland |
| `macos11-arm64` | macOS 11 and later, Apple silicon |
| `macos11-x86_64` | macOS 11 and later, Intel |

A program for Linux needs the C library of the build or a newer one. CI uses
the libraries of Debian 12. To do the same, run
`tools/setup-linux-sysroot.sh ~/clang-retro` before step 1, and give
`-DCMAKE_SYSROOT=$CLANG_RETRO/sysroots/linux-x64` to CMake.

These functions are only in the Windows program:

- `Copy Link`
- Scripts in VBScript
- Sign-on with the Windows account (Kerberos), and the Windows certificates.

## Make the disk image for macOS

    pip install -r tools/mac-requirements.txt
    tools/collect-licenses.sh macos11-arm64
    tools/package-mac.sh OpenPCOMM.dmg 11.0 licenses \
      build/macos11-arm64/app/openpcomm build/macos11-x86_64/app/openpcomm

The script operates on Linux. It makes one program for the two processors.
`tools/mac-smoke.sh` examines the disk image on a Mac.

The program has an ad hoc signature, without a certificate. Apple silicon
needs a signature, but macOS shows a warning for a program without a
certificate from Apple.

| File | Contents |
| --- | --- |
| `mac/dmg/background.svg` | The background of the disk image |
| `mac/dmg/background.tiff`, `mac/openpcomm.icns` | The background and the icon. `tools/make-mac-art.py` makes them |
| `tools/make-mac-dmg.py` | The position of the icons in the window |

## Build the DOS program

Refer to [DOS details](dos-details.md#build).

## Build the web page

1. Install Emscripten. This downloads approximately 300 MB.

       tools/setup-web.sh ~/emsdk
       export EMSDK=~/emsdk

2. Build and test the page. The tests need Node.js 22 or later.

       cmake --preset web
       cmake --build --preset web
       node --test web/tests/*.mjs

The page is the directory `build/web/page`. [The web page](web.md) tells
how it operates.

## Open the window in a test

    tools/window-smoke.sh build/win7-x64/app/openpcomm.exe OpenPCOMM window.png

The script starts its own display, waits for the window and saves a
picture. A Windows program starts in Wine. Install the package `fonts-wine` also. Without it, Wine shows
digits on the buttons of the title bar. Windows draws its own buttons.

## CI

| Workflow | When | Work |
| --- | --- | --- |
| `pull-request.yml` | Each pull request | The libraries that changed, and the libraries that use them |
| `main.yml` | Each commit on `main` | The full project, the release `latest-build`, and the release of the web page if `web/VERSION` has a new number |

Both use the jobs in `build.yml`. `tools/ci-changes.sh` finds the
libraries that changed. CI keeps the packages, the compiler, MFC and the
object files in a cache.

## The latest build

After each green build of `main`, CI replaces the files of the pre-release
[latest-build](https://github.com/OpenPCOMM/PCOMM/releases/tag/latest-build).
The names of the files do not change, so links to them stay correct. If the
build of an older commit ends last, CI keeps the newer files.

| File | Work |
| --- | --- |
| `tools/package-latest.sh` | Makes the files from the CI artifacts |
| `.github/latest-build.md` | The text of the release |
| `.github/actions/latest-build` | Moves the tag and replaces the files. The gateway repository uses it too |

To add a program, upload its CI artifact in `build.yml`. Then add one line
to `tools/package-latest.sh` and one to `.github/latest-build.md`.

## Versions of the compiler and MFC

- `cmake/mfc-commit.txt` gives the commit of clang-retro/mfc.
- clang-retro has only nightly releases. CI uses the newest one. The CI
  artifact of each build has `BRANCHES.txt`, which gives its version.

## Code from other projects

[THIRD-PARTY.md](../THIRD-PARTY.md) gives the code, its origin and its
license.
