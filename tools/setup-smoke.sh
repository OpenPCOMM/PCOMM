#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Test the setup program for Windows in Wine: the silent mode, the
# components, an upgrade and the uninstaller.
#
#   tools/setup-smoke.sh SETUP [PICTURE]
#
#   SETUP     The setup program.
#   PICTURE   The .png file to write with the first page of the setup program.
#
# It needs wine for 32-bit and 64-bit programs, Xvfb, xdotool and ImageMagick.
# It makes its own Windows folders, and does not change those of the user.
set -euo pipefail
setup=$(realpath "${1:?usage: tools/setup-smoke.sh SETUP [PICTURE]}")
picture=${2:-}
work=$(mktemp -d)
export WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml='
settings='HKCU\Software\OpenPCOMM\OpenPCOMM\Settings'
uninstall='Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenPCOMM'

Xvfb -displayfd 3 -screen 0 1024x768x24 3> "$work/screen" 2> /dev/null &
xvfb=$!
# finish: stop the programs and the display that this script started.
finish() {
  if [ -n "${WINEPREFIX:-}" ]; then wineserver --kill || true; fi
  kill "$xvfb" 2> /dev/null || true
  rm -r "$work"
}
trap finish EXIT
while [ ! -s "$work/screen" ]; do sleep 0.1; done
DISPLAY=:$(cat "$work/screen")
export DISPLAY

# fail TEXT: stop the test.
fail() {
  echo "setup: $WINEARCH: $*" >&2
  exit 1
}

# run CODE OPTION...: start the setup program without windows. CODE is the
# exit code that the test expects.
run() {
  local wanted=$1 code=0
  shift
  timeout 120 wine "$setup" /S "$@" || code=$?
  [ "$code" = "$wanted" ] || fail "the options '$*' gave the code $code and not $wanted"
}

# remove FOLDER OPTION...: start the uninstaller and wait for its end. It
# continues as a copy of itself.
remove() {
  timeout 120 wine "$1/uninstall.exe" /S "${@:2}"
  timeout 120 wineserver --wait
}

# has FILE...: the files are there.
has() { for file in "$@"; do [ -e "$file" ] || fail "$file is missing"; done; }
# has_not FILE...: the files are not there.
has_not() { for file in "$@"; do [ ! -e "$file" ] || fail "$file is there"; done; }
# registry COMMAND KEY [OPTION...]: use the registry of this version of Windows.
# On 64-bit Windows, wine can start the 32-bit program, which sees other keys.
registry() { wine reg "$@" "/reg:${WINEARCH#win}"; }
# has_key KEY [OPTION...]: the registry has a key or a value.
has_key() { registry query "$@" > /dev/null 2>&1 || fail "the registry does not have $*"; }
# has_no_key KEY [OPTION...]: the registry does not have a key or a value.
has_no_key() { ! registry query "$@" > /dev/null 2>&1 || fail "the registry has $*"; }

# test_setup ARCHITECTURE KIND FOLDER: test the setup program on one version
# of Windows. KIND is the text of "file" for the correct program, and FOLDER
# the folder for programs.
test_setup() {
  export WINEARCH=$1 WINEPREFIX=$work/$1
  local folder=$WINEPREFIX/drive_c/$3/OpenPCOMM
  local type='HKLM\Software\Classes\.ws'
  local menu="$WINEPREFIX/drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs/OpenPCOMM.lnk"
  wineboot --init
  wineserver --wait

  # A different program opened the files before. The user has a setting.
  registry add "$type" /ve /d Other.Program /f > /dev/null
  registry add "$settings" /v Language /d de /f > /dev/null

  run 3 /COMPONENTS=dlls,other
  has_not "$folder"
  run 0
  has "$folder"/{openpcomm,uninstall}.exe "$folder"/pcshll32.dll "$folder"/printers/pcl5.def "$folder"/licenses "$menu"
  has_not "$folder"/programming
  file "$folder/openpcomm.exe" | grep -q "$2" || fail "this is not the correct program"
  if [ "$1" = win64 ]; then has "$folder"/dll32/pcshll32.dll; else has_not "$folder"/dll32; fi
  registry query "$type" /ve | grep -q OpenPCOMM.Profile || fail "the program does not open .ws files"
  has_key 'HKLM\Software\OpenPCOMM\Program'
  has_key "HKLM\\$uninstall" /v DisplayVersion

  # The setup program stops if a program uses the files. The first start
  # writes the automation objects to the registry.
  printf '[Telnet3270]\r\nHostName=127.0.0.1\r\n' > "$folder/mine.ws"
  wine "$folder/openpcomm.exe" &
  timeout 60 xdotool search --sync --onlyvisible --name OpenPCOMM > /dev/null
  run 4
  has "$folder"/{openpcomm,uninstall}.exe
  wineserver --kill
  wait %wine 2> /dev/null || true
  has_key 'HKCU\Software\OpenPCOMM\Program'

  # An upgrade with a different selection, then one that keeps it.
  for options in /COMPONENTS=dlls,programming,policies ''; do
    # shellcheck disable=SC2086
    run 0 $options
    has "$folder"/{openpcomm.exe,pcshll32.dll,mine.ws} "$folder"/programming/x86/ehlapi32.lib \
      "$folder"/policies/en-US/openpcomm.adml
    has_not "$folder"/printers "$menu"
    registry query "$type" /ve | grep -q Other.Program || fail "the first type of the .ws files is not there"
  done

  remove "$folder"
  # Only the file of the user stays.
  [ "$(ls "$folder")" = mine.ws ] || fail "the uninstaller does not remove: $(ls "$folder")"
  has_key "$settings" /v Language
  has_no_key 'HKCU\Software\OpenPCOMM\Program'
  has_no_key 'HKLM\Software\OpenPCOMM'
  has_no_key "HKLM\\$uninstall"
  has_no_key 'HKCU\Software\Classes\PCOMM.autECLSession'

  # An installation for one user, in a selected folder.
  # The option /D cannot have quotes, thus the path is two arguments.
  run 0 /CurrentUser '/D=C:\My' 'programs\PCOMM'
  has "$WINEPREFIX/drive_c/My programs/PCOMM/openpcomm.exe"
  has_key "HKCU\\$uninstall" /v Components
  has_no_key "HKLM\\$uninstall"
  remove "$WINEPREFIX/drive_c/My programs/PCOMM" /CurrentUser
  has_not "$WINEPREFIX/drive_c/My programs/PCOMM"
  has_no_key "HKCU\\$uninstall"
}

test_setup win64 x86-64 'Program Files'
if [ -n "$picture" ]; then
  wine "$setup" &
  window=$(timeout 60 xdotool search --sync --onlyvisible --name OpenPCOMM | head -n 1)
  sleep 2
  import -window "$window" "$picture"
  wineserver --kill
fi
wineserver --kill || true
test_setup win32 80386 'Program Files'
echo "setup: all tests are good"
