#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Collect the licenses of the libraries that a program contains, for its
# package.
#
#   tools/collect-licenses.sh PRESET [RUNTIME]
#
#   PRESET    The CMake preset of the program.
#   RUNTIME   The directory with the licenses of the runtime libraries.
#
# The script writes the directory "licenses" and the file BRANCHES.txt, which
# gives the version of the compiler. Set CLANG_RETRO to its directory.
set -eu
preset=$1 runtime=${2:-}
if [ -n "$runtime" ]; then cp -r "$runtime" licenses; else mkdir licenses; fi
cp third_party/dmodem-vt/syncterm-fonts-LGPL-2.0.txt licenses
# The tables of the code pages come from x3270 and ICU.
cp third_party/licenses/*.txt licenses
# Each program has parts of libc++ or compiler-rt.
[ -d licenses/llvm ] || cp "$CLANG_RETRO/share/licenses/LLVM-LICENSE.TXT" licenses
# The C library of DOS is picolibc.
[ "$preset" != dos32 ] || cp "$CLANG_RETRO/share/licenses/COPYING.picolibc" licenses
cp "$CLANG_RETRO/BRANCHES.txt" .
[ -d "build/$preset/app" ] || exit 0

# The programs with windows also have MFC, mbedTLS and Lua. The compiler
# runtime has the same license as MFC.
cp "$CLANG_RETRO/mfc/$preset/LICENSE" licenses/MFC-license.txt
cp "build/$preset"/third_party/mbedtls/mbedtls-*/LICENSE licenses/mbedTLS-license.txt
# Lua has its license at the end of this file.
sed -n '/^\* Copyright/,/^\* SOFTWARE/p' "build/$preset"/third_party/lua/lua-*/src/lua.h > licenses/Lua-license.txt
test -s licenses/Lua-license.txt
