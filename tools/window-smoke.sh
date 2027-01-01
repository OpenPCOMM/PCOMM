#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Start a program, wait for its window and save a picture. A Windows program
# starts in Wine.
#
#   tools/window-smoke.sh PROGRAM TITLE PICTURE [ARGUMENT...]
#
#   PROGRAM   The program for Linux, or the .exe file.
#   TITLE     Text in the title of the window.
#   PICTURE   The .png file to write.
#
# The script fails if the window does not open in 60 seconds, or if the
# program stops before it closes the window. It needs Xvfb, xdotool,
# ImageMagick and wine for Windows or openbox for Linux. It starts its own
# display.
set -eu
program=$1 title=$2 picture=$3
shift 3
export WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml='
screen=$(mktemp)
Xvfb -displayfd 3 -screen 0 1280x960x24 3>"$screen" 2>/dev/null &
xvfb=$!
app=
manager=
# finish: stop the program and the display that this script started.
finish() {
  [ -z "$app" ] || kill "$app" 2>/dev/null || true
  [ -z "$manager" ] || kill "$manager" 2>/dev/null || true
  kill "$xvfb" 2>/dev/null || true
  rm -f "$screen"
}
trap finish EXIT
while [ ! -s "$screen" ]; do sleep 0.1; done
DISPLAY=:$(cat "$screen")
export DISPLAY

case $program in
*.exe) wine "$program" "$@" & ;;
*)
  # A window manager changes when a window becomes visible, as on a desktop.
  : > "$screen"
  openbox --startup "sh -c 'echo ready > $screen'" >/dev/null 2>&1 &
  manager=$!
  while [ ! -s "$screen" ]; do kill -0 "$manager"; sleep 0.1; done
  "$program" "$@" &
  ;;
esac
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
