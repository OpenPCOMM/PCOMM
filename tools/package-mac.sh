#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Make a disk image (.dmg) from the programs of one or more processors.
#
#   tools/package-mac.sh OUT.dmg MINIMUM LICENSES PROGRAM...
#
#   OUT.dmg    The disk image to write.
#   MINIMUM    The oldest version of the system that can start the program.
#   LICENSES   The directory with the licenses of the runtime libraries.
#   PROGRAM    A program for each processor.
#
# The script joins the programs, makes OpenPCOMM.app and signs it without a
# certificate. Apple silicon does not start a program that has no signature.
# Set CLANG_RETRO to the directory of the compiler. The script downloads
# rcodesign, which signs on Linux, and keeps it in that directory.
set -eu
out=$1 minimum=$2 licenses=$3
shift 3
here=$(cd "$(dirname "$0")" && pwd)
root=$here/..
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT

# get_rcodesign: install rcodesign if it is not there.
get_rcodesign() {
  version=0.29.0
  sum=dbe85cedd8ee4217b64e9a0e4c2aef92ab8bcaaa41f20bde99781ff02e600002
  rcodesign=$CLANG_RETRO/rcodesign-$version
  [ -x "$rcodesign" ] && return
  name=apple-codesign-$version-x86_64-unknown-linux-musl
  curl -fsSL --retry 5 -o "$temp/$name.tar.gz" \
    "https://github.com/indygreg/apple-platform-rs/releases/download/apple-codesign%2F$version/$name.tar.gz"
  echo "$sum  $temp/$name.tar.gz" | sha256sum -c --quiet
  tar -C "$temp" -xzf "$temp/$name.tar.gz"
  cp "$temp/$name/rcodesign" "$rcodesign"
}

app=$temp/OpenPCOMM.app
version=$(sed -n 's/^project(OpenPCOMM VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
"${LIPO:-$CLANG_RETRO/bin/llvm-lipo}" -create "$@" -output "$app/Contents/MacOS/OpenPCOMM"
chmod 755 "$app/Contents/MacOS/OpenPCOMM"
sed "s/@VERSION@/$version/; s/@MINIMUM@/$minimum/" "$root/mac/Info.plist.in" > "$app/Contents/Info.plist"
printf 'APPL????' > "$app/Contents/PkgInfo"
cp "$root/mac/openpcomm.icns" "$root/LICENSE" "$root/THIRD-PARTY.md" "$app/Contents/Resources/"
cp -r "$licenses" "$app/Contents/Resources/licenses"

# The systems before Mac OS X 10.5 do not use signatures.
case $minimum in
10.*) ;;
*)
  get_rcodesign
  "$rcodesign" sign "$app"
  ;;
esac
# Each Mac target of MFC has the same script.
for make_dmg in "$CLANG_RETRO"/mfc/macos*/share/libmfc/make-dmg.py; do :; done
python3 "$here/make-mac-dmg.py" "$make_dmg" "$app" "$out"
echo "$out"
