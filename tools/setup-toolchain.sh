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
  macosx10.4-ppc | macosx10.4-i386) echo sysroots/macosx10.4 ;;
  macos-classic-ppc | macos-classic-68k) echo sysroots/macos-classic ;;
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

# install_cctools: build the linker of Apple, which links for PowerPC. It needs
# the packages automake, autoconf, clang, libtool, libssl-dev and uuid-dev.
install_cctools() {
  git clone -q --depth 1 https://github.com/clang-retro/dos-sdk "$temp/dos-sdk"
  PREFIX=$dir/cctools SRC=$temp/cctools-port \
    sh "$temp/dos-sdk/scripts/build-cctools-ppc.sh" > "$temp/cctools.log" 2>&1 ||
    { tail -n 30 "$temp/cctools.log" >&2; exit 1; }
}

# tiger_config TARGET PROCESSOR RUNTIME: write the configuration of the
# compiler for Mac OS X 10.4. A "$" at the start of a line is for the linker.
tiger_config() {
  cat > "$dir/bin/$1.cfg" <<CONFIG
# Mac OS X 10.4 and 10.5. tools/setup-toolchain.sh of OpenPCOMM made this file.
--target=$2-apple-macosx10.4
-isysroot <CFGDIR>/../sysroots/macosx10.4/MacOSX10.4.sdk
-nostdinc++
-isystem <CFGDIR>/../sysroots/macosx10.4/include/c++/v1
-isystem <CFGDIR>/../mfc/$1/include/macosx
-DWINPORT_MACOSX_COMPAT
-fuse-ld=<CFGDIR>/../cctools/bin/powerpc-apple-darwin8-ld
-nostdlib++
-L<CFGDIR>/../sysroots/macosx10.4/lib
\$-lc++
\$-lc++abi
\$-lunwind
\$<CFGDIR>/../sysroots/macosx10.4/lib/darwin/$3
CONFIG
}

# tiger_mfc TARGET PROCESSOR RUNTIME: build MFC for Mac OS X 10.4.
tiger_mfc() {
  [ -x "$dir/cctools/bin/powerpc-apple-darwin8-ld" ] || install_cctools
  tiger_config "$@"
  # Some versions of the sysroot have the headers of C++ in the SDK. MFC and
  # the configuration find them next to the libraries.
  headers=$dir/sysroots/macosx10.4/include/c++
  if [ ! -d "$headers" ]; then
    mkdir -p "${headers%/*}"
    ln -sfn ../MacOSX10.4.sdk/usr/include/c++ "$headers"
  fi
  cp -r "$temp/mfc/port/compat/macosx" "$out/include/macosx"
  portable_mfc "$1" TARGET="$2-apple-macosx10.4" \
    SDK="$dir/sysroots/macosx10.4/MacOSX10.4.sdk" LIBCXX="$dir/sysroots/macosx10.4"
}

# classic_mfc TARGET TRIPLE [FLAG]: build MFC for the classic Mac OS, and write
# the configuration of the compiler. tools/macapp.py of the sysroot links the
# program, not the compiler.
classic_mfc() {
  cat > "$dir/bin/$1.cfg" <<CONFIG
# Classic Mac OS. tools/setup-toolchain.sh of OpenPCOMM made this file.
--target=$2
-nostdlib
-nostdinc++
-isystem <CFGDIR>/../sysroots/macos-classic/lib/include/c++/v1/$2
-isystem <CFGDIR>/../sysroots/macos-classic/lib/include/c++/v1
-isystem <CFGDIR>/../mfc/$1/include/macos
-isystem <CFGDIR>/../sysroots/macos-classic/lib/include
-isystem <CFGDIR>/../sysroots/macos-classic/include
-D_GNU_SOURCE
-femulated-tls
-ffunction-sections
-fdata-sections
${3:-}
CONFIG
  cp -r "$temp/mfc/port/compat/macos" "$out/include/macos"
  portable_mfc "$1" TARGET="$2" MACSDK="$dir/sysroots/macos-classic"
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
  PATH="$dir/cctools/bin:$PATH" make -s -C "$temp/mfc" -j"$(nproc)" BIN="$dir/bin" OUT="$temp/$target" "$@" $libraries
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
  build_mfc "$target" libmfcu.a libwinport.a -- "$@"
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
  mkdir -p "$out/lib" "$out/include"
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
      portable_mfc "$target" STDLIB= TARGET=x86_64-linux-gnu SYSROOT="$sysroot"
      ;;
    macos11-*)
      portable_mfc "$target" STDLIB= TARGET="${target#macos11-}-apple-macos11" \
        SYSROOT="$dir/sysroots/macos11/MacOSX.sdk"
      ;;
    macosx10.4-ppc) tiger_mfc "$target" powerpc libclang_rt.ppc_osx.a ;;
    macosx10.4-i386) tiger_mfc "$target" i386 libclang_rt.osx.a ;;
    macos-classic-ppc) classic_mfc "$target" powerpc-apple-macos9 ;;
    macos-classic-68k) classic_mfc "$target" m68k-apple-macos -mcmodel=large ;;
    esac
    ;;
  esac
  [ -d "$out/include/libmfc" ] || cp -r "$temp/mfc/include/." "$out/include"
  cp "$temp/mfc/LICENSE" "$out/"
  echo "$commit" > "$out/commit.txt"
done
echo "$dir"
