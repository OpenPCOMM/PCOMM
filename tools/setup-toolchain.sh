#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Install the clang-retro compiler, and build its MFC for the targets.
#
#   tools/setup-toolchain.sh DIR [TARGET...]
#
#   DIR      The directory for the compiler. Set CLANG_RETRO to it later.
#   TARGET   A target of the list below. The default is the two Windows
#            targets. The target dos32 has no MFC.
#
# The script keeps the parts that are already in DIR. It needs curl, git,
# make, tar and xz.
set -eu
dir=${1:?usage: tools/setup-toolchain.sh DIR [TARGET...]}
shift
[ $# -gt 0 ] || set -- win7-x64 win32-picolibc
here=$(cd "$(dirname "$0")" && pwd)
commit=$(cat "$here/../cmake/mfc-commit.txt")
mkdir -p "$dir"
dir=$(cd "$dir" && pwd)
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT

# sysroot_of TARGET: print the directory of the sysroot that a target uses.
# A program for Linux uses the libraries of this computer, or those of
# tools/setup-linux-sysroot.sh.
sysroot_of() {
  case $1 in
  win7-x64) echo sysroots/win-vista-x64 ;;
  win32-picolibc) echo sysroots/win32-picolibc ;;
  dos32) echo i386-msdos ;;
  linux-x64) echo bin ;;
  macos11-arm64 | macos11-x86_64) echo sysroots/macos11 ;;
  *) echo "error: unknown target $1" >&2; exit 2 ;;
  esac
}

# install_compiler: install the compiler without a sysroot.
install_compiler() {
  url=https://github.com/clang-retro/toolchain/releases/download/nightly
  file=clang-retro-core-linux-x86_64.tar.xz
  curl -fsSL --retry 5 -o "$temp/$file" "$url/$file"
  curl -fsSL --retry 5 "$url/SHA256SUMS" | grep " \*\{0,1\}$file\$" > "$temp/sums"
  (cd "$temp" && sha256sum -c --quiet sums)
  tar -C "$dir" --strip-components=1 -xJf "$temp/$file"
}

# build_mfc TARGET LIBRARY... [-- ARGUMENT...]: build libraries of MFC in
# $temp/TARGET and copy them to $out/lib.
build_mfc() {
  target=$1 libraries=
  shift
  while [ $# -gt 0 ] && [ "$1" != -- ]; do
    libraries="$libraries $temp/$target/$1"
    shift
  done
  shift
  # The names have no spaces, so the shell can split them.
  # shellcheck disable=SC2086
  make -s -C "$temp/mfc" -j"$(nproc)" BIN="$dir/bin" OUT="$temp/$target" "$@" $libraries
  # shellcheck disable=SC2086
  cp $libraries "$out/lib/"
}

# portable_mfc TARGET ARGUMENT...: build MFC with its portable layer, for a
# system other than Windows. The directories are those of its package.
portable_mfc() {
  target=$1
  shift
  mkdir -p "$out/include/libmfc" "$out/share/libmfc"
  cp "$temp/mfc"/include/*.* "$out/include/libmfc/"
  cp -r "$temp/mfc/port/include" "$out/include/libmfc/winport"
  cp "$temp/mfc/port/tools/res2cpp.py" "$temp/mfc/tools/make-dmg.py" "$out/share/libmfc/"
  build_mfc "$target" libmfcu.a libwinport.a -- STDLIB= "$@"
}

sysroots=
for target in "$@"; do
  name=$(sysroot_of "$target")
  if [ "$name" = bin ]; then
    [ -d "$dir/bin" ] || install_compiler
  elif [ ! -d "$dir/$name" ]; then
    sysroots="$sysroots ${name##*/}"
  fi
done
if [ -n "$sysroots" ]; then
  curl -fsSL --retry 5 -o "$temp/install.sh" \
    https://raw.githubusercontent.com/clang-retro/toolchain/main/packaging/install.sh
  # The names have no spaces, so the shell can split them.
  # shellcheck disable=SC2086
  sh "$temp/install.sh" -p "$dir" $sysroots
fi

for target in "$@"; do
  [ "$target" != dos32 ] || continue
  out=$dir/mfc/$target
  [ "$(cat "$out/commit.txt" 2>/dev/null)" = "$commit" ] && continue
  if [ ! -d "$temp/mfc" ]; then
    git init -q "$temp/mfc"
    git -C "$temp/mfc" fetch -q --depth 1 https://github.com/clang-retro/mfc "$commit"
    git -C "$temp/mfc" checkout -q FETCH_HEAD
  fi
  rm -rf "$out"
  mkdir -p "$out/lib"
  case $target in
  # The 64-bit Windows program uses the Unicode library, the 32-bit one ANSI.
  win*-x64) build_mfc "$target" libmfcu.a -- CFG="$dir/bin/$target.cfg" CXXFLAGS=-Os ;;
  win*) build_mfc "$target" libmfc.a -- CFG="$dir/bin/$target.cfg" CXXFLAGS=-Os ;;
  *)
    # The portable layer has a software renderer for OpenGL.
    git -C "$temp/mfc" submodule -q update --init --depth 1
    case $target in
    linux-x64)
      sysroot=$dir/sysroots/linux-x64
      [ -d "$sysroot" ] || sysroot=
      # Without these files, MFC builds, but its programs show no window.
      for header in X11/Xlib.h wayland-client.h xkbcommon/xkbcommon.h; do
        [ -f "$sysroot/usr/include/$header" ] ||
          { echo "error: install the package that has $header" >&2; exit 1; }
      done
      portable_mfc "$target" TARGET=x86_64-linux-gnu SYSROOT="$sysroot"
      ;;
    macos11-*)
      portable_mfc "$target" TARGET="${target#macos11-}-apple-macos11" \
        SYSROOT="$dir/sysroots/macos11/MacOSX.sdk"
      ;;
    esac
    ;;
  esac
  [ -d "$out/include/libmfc" ] || cp -r "$temp/mfc/include" "$out/include"
  cp "$temp/mfc/LICENSE" "$out/"
  echo "$commit" > "$out/commit.txt"
done
echo "$dir"
