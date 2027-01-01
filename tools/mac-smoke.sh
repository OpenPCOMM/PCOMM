#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Examine the disk image on a Mac: open it, install the program and start it.
#
#   tools/mac-smoke.sh IMAGE.dmg OUT
#
#   IMAGE.dmg   The disk image.
#   OUT         The directory for the pictures of the screen.
#
# The script fails if the image or the signature has an error, or if the
# program does not open its window.
set -eu
image=$1 out=$2
mkdir -p "$out"
volume=/Volumes/OpenPCOMM
temp=$(mktemp -d)
app=
failed=0

# finish: stop the program and remove the disk image from the desktop.
finish() {
  [ -z "$app" ] || kill "$app" 2>/dev/null || true
  hdiutil detach -quiet -force "$volume" 2>/dev/null || true
  rm -rf "$temp"
}
trap finish EXIT

# windows NAME: print the number of windows that the program NAME shows.
windows() {
  osascript -l JavaScript - "$1" <<'SCRIPT'
ObjC.import('CoreGraphics');
function run(argv) {
  const list = ObjC.deepUnwrap(ObjC.castRefToObject(
      $.CGWindowListCopyWindowInfo($.kCGWindowListOptionOnScreenOnly, 0)));
  return list.filter(w => w.kCGWindowOwnerName === argv[0] && w.kCGWindowLayer === 0
      && w.kCGWindowBounds.Width > 100).length;
}
SCRIPT
}

# wait_window NAME: wait until the program NAME shows a window.
wait_window() {
  tries=0
  until [ "$(windows "$1")" -gt 0 ]; do
    tries=$((tries + 1))
    [ "$tries" -lt 60 ] || { echo "error: no window of $1" >&2; return 1; }
    sleep 1
  done
  sleep 3
}

# The log of the command tells the cause of an error.
hdiutil verify "$image" || { hdiutil verify -verbose "$image" || hdiutil imageinfo -verbose "$image" || true; failed=1; }
hdiutil attach -noautoopen "$image" || hdiutil attach -noautoopen -verbose "$image"
ls -la "$volume"
[ "$(readlink "$volume/Applications")" = /Applications ]
open "$volume"
wait_window Finder || true
screencapture -x "$out/disk-image.png"

cp -R "$volume/OpenPCOMM.app" "$temp/"
codesign --verify --deep --strict --verbose=2 "$temp/OpenPCOMM.app"
lipo -info "$temp/OpenPCOMM.app/Contents/MacOS/OpenPCOMM"
osascript -e 'tell application "Finder" to close every window' || true
"$temp/OpenPCOMM.app/Contents/MacOS/OpenPCOMM" &
app=$!
wait_window OpenPCOMM || { screencapture -x "$out/program.png"; exit 1; }
screencapture -x "$out/program.png"
kill -0 "$app"
[ "$failed" = 0 ]
echo "pictures: $out"
