#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Install the clang-retro compiler and build its MFC for the Windows targets.
#
#   tools/setup-windows.sh DIR [TARGET...]
#
#   DIR      The directory for the compiler. Set CLANG_RETRO to it later.
#   TARGET   win7-x64 or win32-picolibc. The default is both.
#
# The script keeps the parts that are already in DIR. It needs curl, git,
# make, tar and xz.
set -eu
dir=${1:?usage: tools/setup-windows.sh DIR [TARGET...]}
shift
[ $# -gt 0 ] || set -- win7-x64 win32-picolibc
here=$(cd "$(dirname "$0")" && pwd)
commit=$(cat "$here/../cmake/mfc-commit.txt")
mkdir -p "$dir"
dir=$(cd "$dir" && pwd)
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT

# sysroot_of TARGET: print the sysroot that a target uses.
sysroot_of() {
  case $1 in
  win7-x64) echo win-vista-x64 ;;
  win32-picolibc) echo win32-picolibc ;;
  *) echo "error: unknown target $1" >&2; exit 2 ;;
  esac
}

sysroots=
for target in "$@"; do
  name=$(sysroot_of "$target")
  [ -d "$dir/sysroots/$name" ] || sysroots="$sysroots $name"
done
if [ -n "$sysroots" ]; then
  curl -fsSL --retry 5 -o "$temp/install.sh" \
    https://raw.githubusercontent.com/clang-retro/toolchain/main/packaging/install.sh
  # The names have no spaces, so the shell can split them.
  # shellcheck disable=SC2086
  sh "$temp/install.sh" -p "$dir" $sysroots
fi

for target in "$@"; do
  out=$dir/mfc/$target
  [ "$(cat "$out/commit.txt" 2>/dev/null)" = "$commit" ] && continue
  if [ ! -d "$temp/mfc" ]; then
    git init -q "$temp/mfc"
    git -C "$temp/mfc" fetch -q --depth 1 https://github.com/clang-retro/mfc "$commit"
    git -C "$temp/mfc" checkout -q FETCH_HEAD
  fi
  # The 64-bit program uses the Unicode library, the 32-bit program the ANSI one.
  case $target in *-x64) lib=libmfcu.a ;; *) lib=libmfc.a ;; esac
  make -s -C "$temp/mfc" -j"$(nproc)" BIN="$dir/bin" CFG="$dir/bin/$target.cfg" \
    CXXFLAGS=-Os OUT="$temp/$target" "$temp/$target/$lib"
  rm -rf "$out"
  mkdir -p "$out/lib"
  cp -r "$temp/mfc/include" "$out/include"
  cp "$temp/$target/$lib" "$out/lib/"
  cp "$temp/mfc/LICENSE" "$out/"
  echo "$commit" > "$out/commit.txt"
done
echo "$dir"
