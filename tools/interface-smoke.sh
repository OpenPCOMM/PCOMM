#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Test the programming interfaces in Wine, with the program and with the
# host of tools/host-files.py.
#
#   tools/interface-smoke.sh BUILD_DIRECTORY [WORK_DIRECTORY]
#
# It needs python3, wine and xvfb-run.
set -eu
build=$1
work=${2:-$(mktemp -d)}
port=${PORT:-3299}
tools=$(dirname "$0")
export WINEDEBUG="${WINEDEBUG:--all}" WINEDLLOVERRIDES='mscoree,mshtml='

mkdir -p "$work/host"
cp "$build"/app/*.exe "$build"/api/*.dll "$build"/api/*.exe "$work"
printf '[Telnet3270]\r\nHostName=127.0.0.1\r\nHostPortNumber=%s\r\n' "$port" > "$work/test.ws"
printf 'The first line\r\nThe second line\r\n' > "$work/sent.txt"
python3 "$tools/host-files.py" --port "$port" "$work/host" > "$work/host.log" &
host=$!
trap 'kill "$host" 2>/dev/null || true' EXIT
until grep -q waits "$work/host.log"; do kill -0 "$host"; sleep 0.1; done

cd "$work"
# Stop a server that uses a different display.
wineserver --kill || true
wineserver --wait
timeout 120 xvfb-run -a wine interface_test.exe test.ws
timeout 120 xvfb-run -a wine classes_test.exe test.ws
timeout 120 xvfb-run -a wine dde_test.exe test.ws
# The program registered its automation objects during the first test. It
# registers them for the user, but some versions of Wine read only the classes
# of the computer.
wine reg copy 'HKCU\Software\Classes' 'HKLM\Software\Classes' /s /f > registry.log
timeout 120 xvfb-run -a wine automation_test.exe test.ws
timeout 120 xvfb-run -a wine accessibility_test.exe test.ws
wineserver --kill || true
cmp sent.txt back.txt
cmp sent.txt back2.txt
echo "interfaces: all tests are good"
