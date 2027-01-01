#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Make core/src/pc_codepage_tables.cpp from the code pages of Python.

Use: tools/make-pc-codepages.py > core/src/pc_codepage_tables.cpp

Each table has the characters X'80' to X'FF' of one code page for PC files.
The characters before them are ASCII.
"""
NUMBERS = [437, 720, 737, 775, 850, 852, 855, 857, 858, 860, 861, 862, 863, 864, 865, 866, 869, 874,
           1125, 1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258]


def character(number, byte):
    """Return the Unicode number of `byte` in the code page `number`, or 0."""
    try:
        return ord(bytes([byte]).decode(f"cp{number}"))
    except UnicodeDecodeError:
        return 0


def main():
    """Print the C++ source."""
    print("// SPDX-License-Identifier: AGPL-3.0-only")
    print("// tools/make-pc-codepages.py makes this file.")
    print('#include "pc_codepage_tables.h"\n\nnamespace openpcomm::tables {\n')
    print("// clang-format off\nconst PcCodePageData kPcCodePages[] = {")
    for number in NUMBERS:
        values = [f"0x{character(number, byte):04x}," for byte in range(0x80, 0x100)]
        lines = (" ".join(values[i:i + 16]) for i in range(0, 128, 16))
        print(f"    {{{number}, {{\n     " + "\n     ".join(lines) + "}},")
    print("};\nconst std::size_t kPcCodePageCount = sizeof(kPcCodePages) / sizeof(kPcCodePages[0]);")
    print("// clang-format on\n\n}  // namespace openpcomm::tables")


main()
