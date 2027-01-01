#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Draw app/res/toolbar.bmp. Each button has a picture of 26 x 24 pixels.

    tools/make-toolbar.py

The script needs Pillow. The file has 16 colors, because Windows 95 can
show these on each display.
"""
from pathlib import Path

from PIL import Image, ImageDraw

WIDTH, HEIGHT = 26, 24
# The colors that Windows changes to the ones of the user.
GREY, SHADOW, BLACK, WHITE = (192, 192, 192), (128, 128, 128), (0, 0, 0), (255, 255, 255)
BLUE, NAVY, GREEN, RED, YELLOW, TEAL = (0, 0, 255), (0, 0, 128), (0, 128, 0), (255, 0, 0), (255, 255, 0), (0, 128, 128)
OLIVE = (128, 128, 0)
PALETTE = [BLACK, (128, 0, 0), GREEN, OLIVE, NAVY, (128, 0, 128), TEAL, GREY,
           SHADOW, RED, (0, 255, 0), YELLOW, BLUE, (255, 0, 255), (0, 255, 255), WHITE]


def page(draw, left, top, width=11, height=14, color=NAVY):
    """Draw a sheet of paper with lines of text."""
    draw.rectangle((left, top, left + width, top + height), fill=WHITE, outline=BLACK)
    for row in range(top + 3, top + height - 1, 3):
        draw.line((left + 2, row, left + width - 2 - row % 2 * 2, row), fill=color)


def screen(draw, left, top, width=17, height=13, color=NAVY):
    """Draw a terminal with a screen of the given color."""
    right, bottom = left + width, top + height
    draw.rectangle((left, top, right, bottom), fill=WHITE, outline=BLACK)
    draw.rectangle((left + 2, top + 2, right - 2, bottom - 2), fill=color, outline=SHADOW)
    draw.rectangle((left + width // 2 - 2, bottom + 1, left + width // 2 + 3, bottom + 2), fill=BLACK)
    draw.line((left + 3, bottom + 3, right - 3, bottom + 3), fill=BLACK)


def arrow(draw, left, middle, direction, color):
    """Draw a thick arrow that is 9 pixels wide.

    direction is 1 for an arrow to the right and -1 for one to the left.
    """
    tail, head = (left, left + 8) if direction > 0 else (left + 8, left)
    draw.rectangle((min(tail, left + 4), middle - 1, max(tail, left + 4), middle + 1), fill=color)
    draw.polygon([(head, middle), (head - 4 * direction, middle - 4), (head - 4 * direction, middle + 4)], fill=color)


def clipboard(draw, left=3, top=3):
    """Draw a board with a clip."""
    draw.rectangle((left, top, left + 15, top + 18), fill=OLIVE, outline=BLACK)
    draw.rectangle((left + 2, top + 3, left + 13, top + 16), fill=WHITE)
    draw.rectangle((left + 4, top - 2, left + 11, top + 2), fill=GREY, outline=BLACK)


def reels(draw):
    """Draw a cassette, the sign for a macro."""
    draw.rectangle((2, 10, 23, 22), fill=TEAL, outline=BLACK)
    draw.rectangle((5, 12, 20, 18), fill=WHITE, outline=BLACK)
    for left in (6, 15):
        draw.ellipse((left, 13, left + 4, 17), fill=BLACK)
    draw.line((8, 20, 17, 20), fill=BLACK)


def print_screen(draw):
    """A screen above a printer."""
    draw.rectangle((7, 1, 18, 11), fill=NAVY, outline=BLACK)
    draw.line((9, 4, 15, 4), fill=WHITE)
    draw.line((9, 7, 13, 7), fill=WHITE)
    draw.rectangle((2, 11, 23, 18), fill=GREY, outline=BLACK)
    draw.line((3, 12, 22, 12), fill=WHITE)
    draw.rectangle((19, 14, 20, 15), fill=GREEN)
    draw.rectangle((6, 16, 19, 22), fill=WHITE, outline=BLACK)
    draw.line((8, 19, 16, 19), fill=NAVY)


def copy(draw):
    """Two sheets of paper."""
    page(draw, 3, 2)
    page(draw, 10, 7)


def paste(draw):
    """A sheet of paper in front of a clipboard."""
    clipboard(draw, 2)
    page(draw, 12, 8, color=RED)


def send(draw):
    """A sheet of paper that goes to a terminal."""
    page(draw, 0, 5, 7, 12)
    screen(draw, 12, 5, 13, 10, TEAL)
    arrow(draw, 6, 11, 1, RED)


def receive(draw):
    """A sheet of paper that comes from a terminal."""
    screen(draw, 0, 5, 13, 10, TEAL)
    page(draw, 18, 5, 7, 12)
    arrow(draw, 10, 11, -1, BLUE)


def display(draw):
    """A terminal with a cursor and rule lines."""
    screen(draw, 2, 2, 21, 16)
    draw.line((5, 13, 20, 13), fill=RED)
    draw.line((10, 5, 10, 15), fill=RED)
    draw.rectangle((11, 9, 14, 12), fill=WHITE)


def color(draw):
    """A terminal with fields of different colors."""
    screen(draw, 2, 2, 21, 16, BLACK)
    for index, value in enumerate((RED, YELLOW, (0, 255, 0), (0, 255, 255))):
        draw.rectangle((6, 6 + index * 2, 18 - index * 2, 6 + index * 2), fill=value)
    draw.rectangle((6, 14, 14, 14), fill=(255, 0, 255))


def key_map(draw):
    """Two keys that change their places."""
    for left, top, face in ((1, 1, WHITE), (13, 12, YELLOW)):
        draw.rectangle((left, top, left + 11, top + 10), fill=SHADOW, outline=BLACK)
        draw.rectangle((left + 2, top + 1, left + 9, top + 7), fill=face)
    draw.line((5, 7, 7, 3), fill=BLACK)
    draw.line((7, 3, 9, 7), fill=BLACK)
    draw.line((17, 14, 17, 18), fill=BLACK)
    draw.rectangle((17, 14, 20, 18), outline=BLACK)
    draw.line((15, 5, 20, 5), fill=BLUE, width=2)
    draw.polygon([(17, 7), (23, 7), (20, 10)], fill=BLUE)
    draw.line((5, 18, 10, 18), fill=BLUE, width=2)
    draw.polygon([(2, 16), (8, 16), (5, 13)], fill=BLUE)


def record(draw):
    """A cassette and a red circle."""
    reels(draw)
    draw.ellipse((9, 0, 16, 7), fill=RED, outline=BLACK)


def stop(draw):
    """A cassette and a square."""
    reels(draw)
    draw.rectangle((9, 1, 15, 7), fill=BLACK)


def play(draw):
    """A cassette and a green triangle."""
    reels(draw)
    draw.polygon([(9, 0), (9, 8), (16, 4)], fill=GREEN, outline=BLACK)


def quit_(draw):
    """A cassette and a red cross."""
    reels(draw)
    draw.line((9, 1, 15, 7), fill=RED, width=2)
    draw.line((15, 1, 9, 7), fill=RED, width=2)


def clipboard_view(draw):
    """A clipboard and a magnifying glass."""
    clipboard(draw, 2)
    for row in (9, 12, 15):
        draw.line((6, row, 13, row), fill=NAVY)
    draw.line((19, 18, 24, 23), fill=BLACK, width=2)
    draw.ellipse((11, 10, 20, 19), fill=(0, 255, 255), outline=BLACK)


def index(draw):
    """An open book with a question mark."""
    draw.polygon([(1, 5), (12, 8), (23, 5), (23, 20), (12, 23), (1, 20)], fill=NAVY, outline=BLACK)
    draw.polygon([(3, 3), (12, 6), (12, 21), (3, 18)], fill=WHITE, outline=BLACK)
    draw.polygon([(21, 3), (12, 6), (12, 21), (21, 18)], fill=WHITE, outline=BLACK)
    draw.line((5, 9, 9, 10), fill=SHADOW)
    draw.line((5, 12, 9, 13), fill=SHADOW)
    # The question mark, two pixels thick.
    for left, top, right, bottom in ((15, 7, 18, 8), (17, 9, 18, 10), (16, 11, 17, 13), (16, 15, 17, 16)):
        draw.rectangle((left, top, right, bottom), fill=RED)


def key(draw):
    """One key. The program uses it for the buttons of the user."""
    draw.rectangle((4, 3, 21, 20), fill=SHADOW, outline=BLACK)
    draw.rectangle((6, 4, 19, 16), fill=WHITE)
    draw.polygon([(13, 6), (17, 10), (14, 10), (14, 14), (11, 14), (11, 10), (9, 10)], fill=BLUE)


def main():
    """Draw all buttons in the order of the type ToolbarPart."""
    buttons = [print_screen, copy, paste, send, receive, display, color, key_map, record, stop, play, quit_,
               clipboard_view, index, key]
    strip = Image.new("RGB", (WIDTH * len(buttons), HEIGHT), GREY)
    for number, button in enumerate(buttons):
        picture = Image.new("RGB", (WIDTH, HEIGHT), GREY)
        button(ImageDraw.Draw(picture))
        strip.paste(picture, (number * WIDTH, 0))
    palette = Image.new("P", (1, 1))
    palette.putpalette([value for entry in PALETTE for value in entry])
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
