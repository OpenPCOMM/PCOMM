#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Make the tables of the EBCDIC code pages from the tables of x3270 and ICU.

Use: tools/make-codepages.py X3270_DIR > core/src/codepage_tables.cpp
     tools/make-codepages.py X3270_DIR double > core/src/double_byte_tables.cpp
     tools/make-codepages.py ICU_DIR icu > core/src/icu_codepage_tables.cpp

X3270_DIR is a copy of https://github.com/pmattes/x3270. The output keeps
the copyright notice of x3270, because its license needs it.
ICU_DIR has the file LICENSE of https://github.com/unicode-org/icu and the .ucm
files of https://github.com/unicode-org/icu-data, charset/data/ucm. x3270 does
not have these code pages.
"""
import pathlib
import re
import sys
import unicodedata

ENTRY = re.compile(
    r'\{\s*"cp(\d+)",\s*\{([^{}]*)\}\s*,\s*"\w+",\s*"(\w+)"\s*,\s*(?:true|false)', re.S)

# The two-byte tables that more than one code page uses.
DOUBLE_PAGES = {930: 930, 939: 930, 1390: 1390, 1399: 1390, 933: 933, 1364: 1364,
                935: 935, 1388: 1388, 937: 937}


# The code pages from ICU: the number, the character set and code page IDs, and
# the file.
ICU_PAGES = [(420, 235, 420, "ibm-420.ucm"), (12712, 1356, 424, "ibm-12712_P100-1998.ucm"),
             (16804, 1461, 420, "ibm-16804_X110-1999.ucm")]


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


def print_start(name):
    """Print the start of a C++ source. Return the source `name` of x3270."""
    source = (pathlib.Path(sys.argv[1]) / "Common" / name).read_text()
    print(f"// The tables in this file come from Common/{name} of x3270,")
    print("// https://github.com/pmattes/x3270. tools/make-codepages.py makes this file.")
    print("// SPDX-License-Identifier: BSD-3-Clause")
    print(source[source.index("/*"):source.index("*/") + 2])
    print('\n#include "codepage_tables.h"\n\nnamespace openpcomm::tables {\n')
    return source


def double_maps(text):
    """Read the two tables of one page from `text`: 512 parts from Unicode
    to EBCDIC, then 512 parts from EBCDIC to Unicode."""
    maps = {}, {}
    parts = re.findall(r'/\* ([0-9a-f]{4}) \*/ (NULL|"[^"]*"(?:\s*"[^"]*")*)', text)
    assert len(parts) == 1024
    for index, (start, value) in enumerate(parts):
        data = bytes(int(x, 16) for x in re.findall(r"\\x([0-9a-f]{2})", value))
        for i in range(0, len(data), 2):
            if code := data[i] << 8 | data[i + 1]:
                maps[index // 512][int(start, 16) + i // 2] = code
    return maps


def literal(character):
    """Return a character for a C++ string."""
    code = ord(character)
    if code == 0:
        return "\\000"
    if code >= 0xA0 and unicodedata.category(character)[0] not in "CMZ":
        return character
    return f"\\u{code:04x}" if code >= 0xA0 else {"\\": "\\\\", '"': '\\"'}.get(character, character)


def print_double():
    """Print the tables for the two-byte characters."""
    source = print_start("unicode_dbcs.c")
    starts = list(re.finditer(r'\{ "cp(\d+)", "(0x[0-9a-f]+)"', source))
    ends = [start.start() for start in starts[1:]] + [source.index("Code page aliases")]
    pages = {int(start.group(1)): (start.group(2), *double_maps(source[start.end():end]))
             for start, end in zip(starts, ends)}
    # This table has no value for the kana that can start a sequence of two
    # characters. The older page has them.
    for code, character in pages[930][2].items():
        pages[1390][2].setdefault(code, character)
    lines = {"": 0}
    places, extras = {}, {}
    for number, (_, to_ebcdic, to_unicode) in pages.items():
        places[number] = []
        first = {}
        for code in sorted(to_unicode):
            first.setdefault(to_unicode[code], code)
        for high in range(0x40, 0x100):
            row = "".join(literal(chr(to_unicode.get(high << 8 | low, 0))) for low in range(0x40, 0x100))
            row = "" if set(row) <= set("\\0") else row
            places[number].append(lines.setdefault(row, len(lines)))
        extras[number] = [(c, e) for c, e in sorted(to_ebcdic.items()) if first.get(c) != e]
    print("// clang-format off\n#ifndef __MSDOS__\nnamespace {\n")
    print("// The characters for the second bytes X'40' to X'FF'. Pages share equal rows.")
    print("const char16_t kRows[][193] = {")
    for row in lines:
        print(f'    u"{row}",')
    print("};")
    for number in pages:
        print(f"\n// The row for each first byte from X'40'.\nconst std::uint16_t kPlaces{number}[192] = {{")
        for i in range(0, 192, 16):
            print("    " + " ".join(f"{place}," for place in places[number][i:i + 16]))
        print("};")
        print(f"\n// A Unicode character, and its code if this is not the first one in the rows.")
        print(f"const std::uint16_t kExtras{number}[][2] = {{")
        for i in range(0, len(extras[number]), 6):
            print("    " + " ".join(f"{{0x{c:04x}, 0x{e:04x}}}," for c, e in extras[number][i:i + 6]))
        print("};")
    print("\n}  // namespace\n\nconst DoubleByteData kDoubleByte[] = {")
    for number, table in sorted(DOUBLE_PAGES.items()):
        print(f"    {{{number}, {pages[table][0]}, kRows, kPlaces{table}, kExtras{table}, "
              f"sizeof(kExtras{table}) / sizeof(kExtras{table}[0])}},")
    print("};\nconst std::size_t kDoubleByteCount = sizeof(kDoubleByte) / sizeof(kDoubleByte[0]);")
    print("#else\n// The DOS program cannot show these characters, and its disk is small.")
    print("const DoubleByteData kDoubleByte[1] = {};\nconst std::size_t kDoubleByteCount = 0;")
    print("#endif\n// clang-format on\n\n}  // namespace openpcomm::tables")


def print_page(number, ids, values):
    """Print one table with 256 characters."""
    print(f"    {{{number}, 0x{ids:08x},\n     {{\n{rows(values)}\n     }}}},")


def print_icu():
    """Print the tables for the code pages from ICU."""
    directory = pathlib.Path(sys.argv[1])
    notice = (directory / "LICENSE").read_text().split("SPDX-License-Identifier")[0].strip()
    print("// The tables in this file come from the .ucm files of ICU,")
    print("// https://github.com/unicode-org/icu-data. tools/make-codepages.py makes this file.")
    print("// SPDX-License-Identifier: Unicode-3.0\n//")
    print("\n".join(f"// {line}".rstrip() for line in notice.splitlines()))
    print('\n#include "codepage_tables.h"\n\nnamespace openpcomm::tables {\n')
    print("// clang-format off\nconst CodePageData kIcuCodePages[] = {")
    for number, charset, page, name in ICU_PAGES:
        values = [0] * 256
        for character, byte in re.findall(r"^<U([0-9A-F]{4})> \\x([0-9A-F]{2}) \|0",
                                          (directory / name).read_text(), re.M):
            # The codes below X'40' are controls, and X'FF' is one too. The
            # controls for the direction have no image.
            if 0x40 <= int(byte, 16) < 0xFF and not 0x200B <= int(character, 16) <= 0x202E:
                values[int(byte, 16)] = int(character, 16)
        print_page(number, charset << 16 | page, values)
    print("};\nconst std::size_t kIcuCodePageCount = sizeof(kIcuCodePages) / sizeof(kIcuCodePages[0]);")
    print("// clang-format on\n\n}  // namespace openpcomm::tables")


def print_single():
    """Print the tables for the one-byte characters."""
    body = strip_comments(print_start("unicode.c"))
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
        print_page(int(number), ids, values)
    print("};\nconst std::size_t kCodePageCount = sizeof(kCodePages) / sizeof(kCodePages[0]);\n")
    apl = numbers(re.search(r"apl2uc\[256\] = \{(.*?)\};", body, re.S).group(1))
    print(f"const std::uint16_t kApl[256] = {{\n{rows(apl)}\n}};\n// clang-format on\n")
    print("}  // namespace openpcomm::tables")


if __name__ == "__main__":
    {"double": print_double, "icu": print_icu}.get("".join(sys.argv[2:]), print_single)()
