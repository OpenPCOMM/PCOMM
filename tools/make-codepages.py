#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Make core/src/codepage_tables.cpp from the tables of x3270.

Use: tools/make-codepages.py X3270_DIR > core/src/codepage_tables.cpp

X3270_DIR is a copy of https://github.com/pmattes/x3270. The output keeps
the copyright notice of x3270, because its license needs it.
"""
import pathlib
import re
import sys

# Code pages with two-byte characters are not in the output. The program
# does not support them yet.
ENTRY = re.compile(
    r'\{\s*"cp(\d+)",\s*\{([^{}]*)\}\s*,\s*"\w+",\s*"(\w+)"\s*,\s*false', re.S)


def strip_comments(text):
    """Remove the C comments from `text`."""
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


def numbers(text):
    """Return the hexadecimal numbers in `text` as a list of integers."""
    return [int(value, 16) for value in re.findall(r"0x[0-9a-fA-F]+", text)]


def rows(values):
    """Format 256 numbers as C++ source, with 8 numbers in each line."""
    lines = (values[i:i + 8] for i in range(0, 256, 8))
    return "\n".join("     " + " ".join(f"0x{v:04x}," for v in line) for line in lines)


def main():
    """Read unicode.c and print the C++ source."""
    source = (pathlib.Path(sys.argv[1]) / "Common" / "unicode.c").read_text()
    notice = source[source.index("/*"):source.index("*/") + 2]
    body = strip_comments(source)
    print("// The tables in this file come from Common/unicode.c of x3270,")
    print("// https://github.com/pmattes/x3270. tools/make-codepages.py makes this file.")
    print("// SPDX-License-Identifier: BSD-3-Clause")
    print(notice)
    print('\n#include "codepage_tables.h"\n\nnamespace openpcomm::tables {\n')
    print("// clang-format off\nconst CodePageData kCodePages[] = {")
    for number, table, charset in ENTRY.findall(body):
        # x3270 starts each table at X'41'. X'40' is a space, and X'FF' is
        # a control code.
        values = [0] * 0x40 + [0x20] + numbers(table)
        values += [0] * (256 - len(values))
        assert len(values) == 256, number
        # A short ID has only the code page. The character set is then 697.
        ids = int(charset, 0)
        if ids <= 0xFFFF:
            ids |= 697 << 16
        print(f"    {{{int(number)}, 0x{ids:08x},\n     {{\n{rows(values)}\n     }}}},")
    print("};\nconst std::size_t kCodePageCount = sizeof(kCodePages) / sizeof(kCodePages[0]);\n")
    apl = numbers(re.search(r"apl2uc\[256\] = \{(.*?)\};", body, re.S).group(1))
    print(f"const std::uint16_t kApl[256] = {{\n{rows(apl)}\n}};\n// clang-format on\n")
    print("}  // namespace openpcomm::tables")


if __name__ == "__main__":
    main()
