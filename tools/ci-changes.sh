#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Find the libraries that a change has an effect on.
#
#   tools/ci-changes.sh BASE
#
#   BASE   The commit before the change. "all" selects everything.
#
# The output has the lines core=, link=, tls=, api=, script=, modem=, sql=, ftp=, sna=, app=, dos=, web= and build=,
# each with true or false. A library is true if its files changed, or if a library that
# it uses changed.
set -eu
core=false link=false tls=false api=false script=false modem=false sql=false ftp=false sna=false app=false dos=false web=false
if [ "$1" = all ]; then
  core=true link=true tls=true api=true script=true modem=true sql=true ftp=true sna=true app=true dos=true web=true
else
  for file in $(git diff --name-only "$1"...HEAD); do
    case $file in
    # Only the secure connections use mbedTLS.
    third_party/mbedtls/* | tls/*) tls=true ftp=true app=true ;;
    # Only the scripts use Lua.
    third_party/lua/* | script/*) script=true app=true ;;
    # The scripts use the same objects as the other programs.
    api/*) api=true script=true app=true ;;
    core/* | third_party/* | CMakeLists.txt | CMakePresets.json) core=true link=true tls=true api=true script=true modem=true sql=true ftp=true sna=true app=true dos=true web=true ;;
    modem/*) modem=true app=true ;;
    sql/*) sql=true app=true ;;
    ftp/*) ftp=true app=true ;;
    sna/*) sna=true app=true ;;
    link/*) link=true tls=true sql=true ftp=true sna=true app=true dos=true web=true ;;
    # A change of the workflows or tools needs a test of each job.
    .github/* | tools/*) core=true link=true tls=true api=true script=true modem=true sql=true ftp=true sna=true app=true dos=true web=true ;;
    cmake/*) tls=true ftp=true script=true app=true dos=true ;;
    app/* | help/* | mac/* | setup/*) app=true ;;
    # The tests read these files, and the program for Windows comes with them.
    printers/* | policies/* | translations/*) core=true app=true ;;
    dos/*) dos=true ;;
    # The page has this file.
    web/* | THIRD-PARTY.md) web=true ;;
    esac
  done
fi
if $core || $link || $tls || $api || $script || $modem || $sql || $ftp || $sna || $app || $dos || $web; then build=true; else build=false; fi
printf 'core=%s\nlink=%s\ntls=%s\napi=%s\nscript=%s\nmodem=%s\nsql=%s\nftp=%s\nsna=%s\napp=%s\ndos=%s\nweb=%s\nbuild=%s\n' "$core" "$link" "$tls" "$api" "$script" "$modem" "$sql" "$ftp" "$sna" "$app" "$dos" "$web" "$build"
