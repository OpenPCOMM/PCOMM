#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Make the packages of the latest build from the CI artifacts.
#
#   tools/package-latest.sh ARTIFACTS OUT
#
#   ARTIFACTS   The directory with one directory for each CI artifact.
#   OUT         The new directory for the files.
#
# To add a program, add a line at the end of this script.
set -eu
artifacts=$(cd "${1:?usage: tools/package-latest.sh ARTIFACTS OUT}" && pwd)
mkdir "${2:?usage: tools/package-latest.sh ARTIFACTS OUT}"
out=$(cd "$2" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# package_program ARTIFACT PROGRAM NAME: make NAME.zip with the program, its
# licenses and the versions of the compiler. PROGRAM is the path in the artifact.
package_program() {
  from=$artifacts/$1
  mkdir -p "$work/$3"
  cp -r "$from/$2" "$from/LICENSE" "$from/THIRD-PARTY.md" "$from/licenses" \
    "$from/BRANCHES.txt" "$work/$3"
  (cd "$work" && zip -qr "$out/$3.zip" "$3")
}

# package_windows TARGET NAME: make NAME.zip with the program, the DLLs of the
# programming interfaces, the printer files, the policies and the files for programmers.
package_windows() {
  from=$artifacts/openpcomm-$1
  mkdir "$work/$2"
  cp -r "$from"/*.dll "$from/programming" "$from/printers" "$from/policies" "$from/INTERFACE-EXCEPTION.md" "$work/$2"
  package_program "openpcomm-$1" "build/$1/app/openpcomm.exe" "$2"
}

cp "$artifacts/openpcomm-setup/openpcomm-setup.exe" "$out"
package_windows win7-x64 openpcomm-windows-x64
package_windows win32-picolibc openpcomm-windows-x86
# CI artifacts do not keep the mode of a file.
chmod +x "$artifacts/openpcomm-linux-x64/build/linux-x64/app/openpcomm"
package_program openpcomm-linux-x64 build/linux-x64/app/openpcomm openpcomm-linux-x64
# The program in each disk image has the licenses.
cp "$artifacts/openpcomm-macos/OpenPCOMM.dmg" "$out/openpcomm-macos.dmg"
cp "$artifacts/openpcomm-macosx/OpenPCOMM.dmg" "$out/openpcomm-macosx.dmg"
# An old Mac opens a MacBinary file directly, thus the licenses are separate.
classic=$artifacts/openpcomm-macos-classic
cp "$classic/OpenPCOMM.bin" "$out/openpcomm-macos-classic.bin"
(cd "$classic" && zip -qr "$out/openpcomm-macos-classic-licenses.zip" LICENSE THIRD-PARTY.md licenses BRANCHES.txt)
package_program openpcomm-dos32 build/dos32/dos/openpcom.exe openpcomm-dos
# The page has its own licenses. The gateway expects it at the top of the file.
(cd "$artifacts/openpcomm-web" && zip -qr "$out/openpcomm-web.zip" .)
