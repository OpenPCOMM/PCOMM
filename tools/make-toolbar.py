#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Draw app/res/toolbar.bmp. Each button has a picture of 16 x 16 pixels.

    tools/make-toolbar.py

The script needs Pillow. The file has 16 colors, because Windows 95 can
show these on each display.
"""
from pathlib import Path

from PIL import Image, ImageDraw

SIZE = 16
# The colors that Windows changes to the ones of the user.
GREY, SHADOW, BLACK, WHITE = (192, 192, 192), (128, 128, 128), (0, 0, 0), (255, 255, 255)
BLUE, NAVY, GREEN, RED, YELLOW, TEAL = (0, 0, 255), (0, 0, 128), (0, 128, 0), (255, 0, 0), (255, 255, 0), (0, 128, 128)
PALETTE = [BLACK, (128, 0, 0), GREEN, (128, 128, 0), NAVY, (128, 0, 128), TEAL, GREY,
           SHADOW, RED, (0, 255, 0), YELLOW, BLUE, (255, 0, 255), (0, 255, 255), WHITE]


def screen(draw, color=NAVY):
    """Draw a terminal with a screen of the given color."""
    draw.rectangle((1, 2, 12, 10), fill=WHITE, outline=BLACK)
    draw.rectangle((3, 4, 10, 8), fill=color)
    draw.line((4, 12, 9, 12), fill=BLACK)
    draw.line((2, 13, 11, 13), fill=BLACK)


def new(draw):
    """A terminal and a star."""
    screen(draw)
    draw.line((12, 9, 12, 15), fill=RED)
    draw.line((9, 12, 15, 12), fill=RED)


def open_(draw):
    """A folder."""
    draw.polygon([(1, 13), (1, 4), (5, 4), (7, 6), (12, 6), (12, 13)], fill=YELLOW, outline=BLACK)
    draw.polygon([(1, 13), (4, 8), (15, 8), (12, 13)], fill=YELLOW, outline=BLACK)


def save(draw):
    """A disk."""
    draw.rectangle((2, 2, 13, 13), fill=NAVY, outline=BLACK)
    draw.rectangle((4, 3, 11, 7), fill=WHITE)
    draw.rectangle((5, 10, 10, 13), fill=GREY)


def plugs(draw, gap):
    """Two plugs with a gap between them."""
    draw.rectangle((2, 5, 6 - gap, 10), fill=GREEN if gap == 0 else SHADOW, outline=BLACK)
    draw.rectangle((8 + gap, 5, 13, 10), fill=GREEN if gap == 0 else SHADOW, outline=BLACK)
    draw.line((0, 8, 2, 8), fill=BLACK)
    draw.line((13, 8, 15, 8), fill=BLACK)


def connect(draw):
    """Plugs that touch."""
    plugs(draw, 0)
    draw.line((6, 7, 8, 7), fill=BLACK)
    draw.line((6, 9, 8, 9), fill=BLACK)


def disconnect(draw):
    """Plugs that do not touch, and a red cross."""
    plugs(draw, 1)
    draw.line((5, 1, 10, 4), fill=RED)
    draw.line((10, 1, 5, 4), fill=RED)


def configure(draw):
    """Three sliders."""
    for row, knob in ((3, 4), (8, 10), (13, 6)):
        draw.line((1, row, 14, row), fill=BLACK)
        draw.rectangle((knob - 1, row - 2, knob + 1, row + 2), fill=TEAL, outline=BLACK)


def font(draw):
    """A large and a small letter A."""
    draw.line((1, 13, 5, 2), fill=BLACK, width=2)
    draw.line((6, 2, 9, 13), fill=BLACK, width=2)
    draw.line((3, 9, 8, 9), fill=BLACK)
    draw.line((10, 13, 12, 8), fill=NAVY)
    draw.line((12, 8, 14, 13), fill=NAVY)
    draw.line((11, 11, 13, 11), fill=NAVY)


def colors(draw):
    """Four squares."""
    for left, top, color in ((2, 2, RED), (8, 2, GREEN), (2, 8, BLUE), (8, 8, YELLOW)):
        draw.rectangle((left, top, left + 5, top + 5), fill=color, outline=BLACK)


def cursor(draw):
    """A screen with rule lines."""
    draw.rectangle((1, 1, 14, 14), fill=WHITE, outline=BLACK)
    draw.line((2, 10, 13, 10), fill=RED)
    draw.line((6, 2, 6, 13), fill=RED)
    draw.rectangle((6, 8, 9, 10), fill=BLACK)


def trace(draw):
    """A page with lines of data."""
    draw.rectangle((3, 1, 12, 14), fill=WHITE, outline=BLACK)
    for row, color in ((4, NAVY), (6, RED), (8, NAVY), (10, RED), (12, NAVY)):
        draw.line((5, row, 10, row), fill=color)


def main():
    """Draw all buttons in the order of the toolbar in openpcomm.rc."""
    buttons = [new, open_, save, connect, disconnect, configure, font, colors, cursor, trace]
    strip = Image.new("RGB", (SIZE * len(buttons), SIZE), GREY)
    for index, button in enumerate(buttons):
        picture = Image.new("RGB", (SIZE, SIZE), GREY)
        button(ImageDraw.Draw(picture))
        strip.paste(picture, (index * SIZE, 0))
    palette = Image.new("P", (1, 1))
    palette.putpalette([value for color in PALETTE for value in color])
    small = strip.quantize(palette=palette, dither=Image.Dither.NONE)
    write_bitmap(small, Path(__file__).parent.parent / "app" / "res" / "toolbar.bmp")


def write_bitmap(image, path):
    """Write a bitmap with 4 bits for each pixel. Pillow cannot write this format."""
    width, height = image.size
    stride = (width * 4 + 31) // 32 * 4
    rows = bytearray()
    for y in range(height - 1, -1, -1):
        row = bytearray(image.getpixel((x, y)) << 4 | image.getpixel((x + 1, y)) for x in range(0, width, 2))
        rows += row.ljust(stride, b"\0")
    number = lambda value, size: value.to_bytes(size, "little")
    table = b"".join(bytes((b, g, r, 0)) for r, g, b in PALETTE)
    offset = 14 + 40 + len(table)
    header = b"BM" + number(offset + len(rows), 4) + number(0, 4) + number(offset, 4)
    info = (number(40, 4) + number(width, 4) + number(height, 4) + number(1, 2) + number(4, 2) + number(0, 4)
            + number(len(rows), 4) + number(0, 4) * 2 + number(16, 4) + number(0, 4))
    path.write_bytes(header + info + table + rows)


if __name__ == "__main__":
    main()
