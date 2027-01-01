#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Start a Windows program in Wine, wait for its window and save a picture.
#
#   tools/wine-smoke.sh PROGRAM TITLE PICTURE [ARGUMENT...]
#
#   PROGRAM   The .exe file.
#   TITLE     Text in the title of the window.
#   PICTURE   The .png file to write.
#
# The script fails if the window does not open in 60 seconds, or if the
# program stops before it closes the window. It needs wine, Xvfb, xdotool
# and ImageMagick. It starts its own display.
set -eu
program=$1 title=$2 picture=$3
shift 3
export WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml='
screen=$(mktemp)
Xvfb -displayfd 3 -screen 0 1280x960x24 3>"$screen" 2>/dev/null &
xvfb=$!
app=
# finish: stop the program and the display that this script started.
finish() {
  [ -z "$app" ] || kill "$app" 2>/dev/null || true
  kill "$xvfb" 2>/dev/null || true
  rm -f "$screen"
}
trap finish EXIT
while [ ! -s "$screen" ]; do sleep 0.1; done
DISPLAY=:$(cat "$screen")
export DISPLAY

wine "$program" "$@" &
app=$!
tries=0
until window=$(xdotool search --onlyvisible --name "$title" 2>/dev/null | head -1) && [ -n "$window" ]; do
  kill -0 "$app" 2>/dev/null || { echo "error: the program stopped" >&2; exit 1; }
  tries=$((tries + 1))
  [ "$tries" -lt 120 ] || { echo "error: no window with the title $title" >&2; exit 1; }
  sleep 0.5
done
sleep "${SETTLE:-2}"
import -window root "$picture"
kill -0 "$app" 2>/dev/null || { echo "error: the program stopped" >&2; exit 1; }
echo "window: $title, picture: $picture"
