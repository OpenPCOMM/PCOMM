#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Make the setup program for Windows. It needs makensis, the package "nsis".
#
#   tools/make-setup.sh ARTIFACTS OUT
#
#   ARTIFACTS   The directory with the CI artifacts openpcomm-win7-x64 and
#               openpcomm-win32-picolibc.
#   OUT         The .exe file to write.
#
# With the variable SIGN_KEYSTORE, tools/sign-windows.sh signs the result.
set -euo pipefail
artifacts=$(cd "${1:?usage: tools/make-setup.sh ARTIFACTS OUT}" && pwd)
out=$(realpath "${2:?usage: tools/make-setup.sh ARTIFACTS OUT}")
root=$(cd "$(dirname "$0")/.." && pwd)
version=$(sed -n 's/^project(.* VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
lists=$(mktemp -d)
trap 'rm -r "$lists"' EXIT

# delete_tree FOLDER DIRECTORY...: write the commands that delete the files of
# the directories from a folder of the installation. The uninstaller must not
# delete files of the user, thus it gets the name of each file.
delete_tree() {
  local folder=$1 directory
  shift
  for directory in "$@"; do (cd "$directory" && find . -mindepth 1 -type f -printf '%P\n'); done |
    sort -u | sed "s|/|\\\\|g; s|.*|Delete \"\$INSTDIR\\\\$folder\\\\&\"|"
  for directory in "$@"; do (cd "$directory" && find . -mindepth 1 -type d -printf '%P\n'); done |
    sort -ru | sed "s|/|\\\\|g; s|.*|RMDir \"\$INSTDIR\\\\$folder\\\\&\"|"
  echo "RMDir \"\$INSTDIR\\$folder\""
}

x64=$artifacts/openpcomm-win7-x64
x86=$artifacts/openpcomm-win32-picolibc
# The setup program puts the libraries into one folder for each processor.
mkdir -p "$lists/programming/x64" "$lists/programming/x86"
cp "$x86"/programming/* "$lists/programming"
mv "$lists"/programming/*.lib "$lists/programming/x86"
cp "$x64"/programming/*.lib "$lists/programming/x64"
{
  delete_tree licenses "$x64/licenses" "$x86/licenses"
  delete_tree printers "$x86/printers"
  delete_tree policies "$x86/policies"
  delete_tree programming "$lists/programming"
} > "$lists/delete.nsh"

sign=()
if [ -n "${SIGN_KEYSTORE:-}" ]; then sign=("-DSIGN=$root/tools/sign-windows.sh"); fi
makensis -V2 -WX -INPUTCHARSET UTF8 "-DARTIFACTS=$artifacts" "-DLISTS=$lists" "-DVERSION=$version" "-DOUT=$out" \
  ${sign[@]+"${sign[@]}"} "$root/setup/openpcomm.nsi"
