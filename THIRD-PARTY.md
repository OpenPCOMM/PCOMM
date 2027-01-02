# Code from other projects

The directory `licenses` of each package has the full texts.

## Libraries in the programs

| Part | Programs | Origin | License |
| --- | --- | --- | --- |
| MFC | Windows, Mac, Linux | [clang-retro/mfc](https://github.com/clang-retro/mfc) | Apache-2.0 with LLVM exceptions |
| stb_truetype, stb_image, stb_image_write | Linux, as a part of MFC | [stb](https://github.com/nothings/stb), Sean Barrett | Public domain or MIT |
| Mbed TLS | Windows, Mac, Linux | [Mbed TLS](https://github.com/Mbed-TLS/mbedtls), Copyright The Mbed TLS Contributors | Apache-2.0 or GPL-2.0-or-later. This project uses Apache-2.0 |
| Lua | Windows, Mac, Linux | [Lua](https://www.lua.org/), Copyright (C) 1994-2025 Lua.org, PUC-Rio | MIT |
| libc++, libc++abi, libunwind and compiler-rt | All | [LLVM](https://llvm.org/), built by [clang-retro](https://clang-retro.github.io/) | Apache-2.0 with LLVM exceptions |
| mingw-w64 runtime and headers | Windows | [mingw-w64](https://www.mingw-w64.org/), Copyright (c) 2009-2013 by the mingw-w64 project | ZPL-2.1, public domain, and BSD or similar for some functions. `licenses/mingw-w64` has the notices |
| picolibc | 32-bit Windows, DOS, classic Mac OS | [picolibc](https://github.com/picolibc/picolibc) | BSD, 3 clauses, and similar |
| libstdc++ and libgcc | 64-bit Windows, Linux, classic Mac OS | [GCC](https://gcc.gnu.org/) | GPL-3.0-or-later with the GCC Runtime Library Exception, which permits all licenses for the program |
| DOS/32A and lwIP | DOS | [clang-retro/dos-sdk](https://github.com/clang-retro/dos-sdk) | BSD and similar |
| musl, Emscripten | Web page | [Emscripten](https://emscripten.org/) | MIT |
| The engine of the setup program | Windows setup | [NSIS](https://nsis.sourceforge.io/), Copyright (C) 1999-2021 Contributors. LZMA: Copyright (C) 1999-2006 Igor Pavlov | zlib/libpng license. LZMA: Common Public License 1.0 with the exception of NSIS |

## Code and data in this repository

| Part | Origin | License |
| --- | --- | --- |
| `cmake/clang-retro.cmake` | [clang-retro/cmake-template](https://github.com/clang-retro/cmake-template) | The Unlicense |
| `web/page/fonts/3270.woff2` | [3270font](https://github.com/rbanffy/3270font), with fewer characters | BSD, 3 clauses. `web/page/fonts/3270-LICENSE.txt` has the text |
| `web/page/fonts/archivo.woff2` | [Archivo](https://github.com/Omnibus-Type/Archivo) | SIL Open Font License 1.1. `web/page/fonts/archivo-LICENSE.txt` has the text |
| `web/page/img/openpcomm-icon-small.svg` | [OpenPCOMM/brand](https://github.com/OpenPCOMM/brand) | [OpenPCOMM artwork license](https://github.com/OpenPCOMM/brand/blob/main/LICENSE-ARTWORK.md). Remove it from a modified version |
| `app/res/openpcomm.ico`, `mac/openpcomm.icns` and `mac/dmg` | [OpenPCOMM/brand](https://github.com/OpenPCOMM/brand) | [OpenPCOMM artwork license](https://github.com/OpenPCOMM/brand/blob/main/LICENSE-ARTWORK.md). Remove it from a modified version |
| The VT code in `third_party/dmodem-vt`, in all programs | [D-Modem/gui](https://github.com/D-Modem/gui), Copyright (C) 2026 D-Modem Authors | AGPL-3.0-only. Its owner also permits it under the commercial license of OpenPCOMM |
| The file transfer code `xfer*` and `zstd_codec.*` in the same directory, in the programs for Windows, macOS and Linux | [D-Modem/gui](https://github.com/D-Modem/gui), Copyright (C) 2026 D-Modem Authors | AGPL-3.0-only. Its owner also permits it under the commercial license of OpenPCOMM |
| The bitmap fonts in `third_party/dmodem-vt/vt_data.c` | [Synchronet](https://gitlab.synchro.net/main/sbbs) ciolib `allfonts.c`, Copyright Rob Swindell and its contributors | LGPL-2.0-or-later, also with the commercial license. The file `syncterm-fonts-LGPL-2.0.txt` has the text |
| The 8x8 and 8x16 glyphs in the same file | [Unscii](http://viznut.fi/unscii/) | Public domain |
| The old character sets in the same file | The Legacy Computing mappings of Rebecca Bettencourt | The notice is in the file |
| The tables in `core/src/codepage_tables.cpp` and `core/src/double_byte_tables.cpp` | [x3270](https://github.com/pmattes/x3270), Copyright (c) 2008-2026 Paul Mattes | BSD, 3 clauses. The file has the full text |
| The tables of IND$FILE in `core/src/ind_file_tables.cpp` | [x3270](https://github.com/pmattes/x3270), Copyright (c) 1996-2026 Paul Mattes, Copyright (c) 1995 Dick Altenbern | BSD, 3 clauses. The file has the full text |
| The tables in `core/src/icu_codepage_tables.cpp` | [ICU](https://github.com/unicode-org/icu-data), Copyright (C) 1991-2026 Unicode, Inc. | Unicode-3.0. The file has the full text |

Give this file and the directory `licenses` to each person who gets the program. The license of x3270
asks for its text with the program.

## License of x3270

> Copyright (c) 1996-2026 Paul Mattes.
> Copyright (c) 1995, Dick Altenbern.
> All rights reserved.
>
> Redistribution and use in source and binary forms, with or without
> modification, are permitted provided that the following conditions are met:
> - Redistributions of source code must retain the above copyright
>   notice, this list of conditions and the following disclaimer.
> - Redistributions in binary form must reproduce the above copyright
>   notice, this list of conditions and the following disclaimer in the
>   documentation and/or other materials provided with the distribution.
> - Neither the names of Paul Mattes nor the names of his contributors
>   may be used to endorse or promote products derived from this software
>   without specific prior written permission.
>
> THIS SOFTWARE IS PROVIDED BY PAUL MATTES "AS IS" AND ANY EXPRESS OR IMPLIED
> WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
> MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO
> EVENT SHALL PAUL MATTES BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
> SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
> PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
> OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
> WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
> OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
> ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
