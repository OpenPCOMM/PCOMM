#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Change a picture of the tests to a PNG file.

    tools/show-picture.py core/tests/data/pictures/shapes.txt shapes.png
"""
import struct
import sys
import zlib

COLORS = [(0, 0, 0), (64, 96, 255), (240, 24, 24), (255, 64, 255),
          (36, 216, 48), (88, 240, 240), (255, 255, 0), (255, 255, 255)]


def read_rows(path):
    """Return the rows of a picture. Each row is a list of colors."""
    rows = []
    with open(path, encoding="ascii") as file:
        next(file)  # The size.
        for line in file:
            if line.startswith("="):
                rows += [rows[-1]] * int(line[1:])
                continue
            row = []
            for run in line.split():
                count, color = run.split(":")
                number = int(color, 16)
                color = COLORS[number] if number < 8 else tuple(number.to_bytes(3, "big"))
                row += [color] * int(count)
            rows.append(row)
    return rows


def write_png(path, rows):
    """Write a PNG file from rows of colors."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 2, 0, 0, 0)
    pixels = b"".join(b"\0" + b"".join(map(bytes, row)) for row in rows)
    with open(path, "wb") as file:
        file.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                   + chunk(b"IDAT", zlib.compress(pixels, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    write_png(sys.argv[2], read_rows(sys.argv[1]))
