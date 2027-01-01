#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Make the icon and the disk image background of the Mac program.

  tools/make-mac-art.py BRAND_LOGO_DIR CHROMIUM

  BRAND_LOGO_DIR  The directory "logo" of OpenPCOMM/brand.
  CHROMIUM        The Chromium program, which draws background.svg.

The script writes mac/openpcomm.icns and mac/dmg/background.tiff. It needs
Pillow. Run it after a change of the logo or of the background.
"""
import io
import pathlib
import struct
import subprocess
import sys
import tempfile

from PIL import Image

MAC = pathlib.Path(__file__).resolve().parent.parent / "mac"
# The icon types that have a PNG file, for Mac OS X 10.5 and later.
PNG_TYPES = {b"ic07": 128, b"ic08": 256, b"ic09": 512, b"ic10": 1024,
             b"ic11": 32, b"ic12": 64, b"ic13": 256, b"ic14": 512}
# The types of color and mask for older systems.
OLD_TYPES = {16: (b"is32", b"s8mk"), 32: (b"il32", b"l8mk"), 128: (b"it32", b"t8mk")}
# The small drawing is clear at this size and below.
SMALL = 32


def pack_bits(data):
    """Compress one color channel with the run-length code of .icns files.

    data: The bytes of the channel.
    """
    out, literal, i = bytearray(), bytearray(), 0

    def flush():
        """Write the bytes that are not in a run."""
        for start in range(0, len(literal), 128):
            part = literal[start:start + 128]
            out.append(len(part) - 1)
            out.extend(part)
        literal.clear()

    while i < len(data):
        run = 1
        while run < 130 and i + run < len(data) and data[i + run] == data[i]:
            run += 1
        if run >= 3:
            flush()
            out += bytes([run + 125, data[i]])
        else:
            literal += data[i:i + run]
        i += run
    flush()
    return bytes(out)


def make_icon(large, small):
    """Return the contents of an .icns file.

    large: The picture for the large sizes.
    small: The picture for the small sizes.
    """
    entries = []

    def resized(size):
        """Return the best picture for an icon of SIZE pixels."""
        return (small if size <= SMALL else large).resize((size, size), Image.LANCZOS)

    for size, (color, mask) in OLD_TYPES.items():
        red, green, blue, alpha = resized(size).split()
        data = b"".join(pack_bits(c.tobytes()) for c in (red, green, blue))
        # The 128-pixel type has four zero bytes before the data.
        entries.append((color, (b"\0" * 4 if size == 128 else b"") + data))
        entries.append((mask, alpha.tobytes()))
    for kind, size in PNG_TYPES.items():
        png = io.BytesIO()
        resized(size).save(png, "PNG", optimize=True)
        entries.append((kind, png.getvalue()))
    body = b"".join(kind + struct.pack(">I", len(data) + 8) + data for kind, data in entries)
    return b"icns" + struct.pack(">I", len(body) + 8) + body


def draw_background(chromium, scale):
    """Draw background.svg and return the picture.

    chromium: The Chromium program.
    scale: The number of pixels for each point.
    """
    with tempfile.TemporaryDirectory() as temp:
        picture = pathlib.Path(temp) / "background.png"
        subprocess.run([chromium, "--headless", "--no-sandbox", "--hide-scrollbars",
                        "--allow-file-access-from-files", "--window-size=660,380",
                        f"--force-device-scale-factor={scale}", f"--screenshot={picture}",
                        (MAC / "dmg/background.svg").as_uri()], check=True, capture_output=True)
        return Image.open(picture).convert("RGB")


def main():
    """Read the arguments and write the two files."""
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    logo = pathlib.Path(sys.argv[1])
    pictures = [Image.open(logo / f"openpcomm-icon{kind}-light.png").convert("RGBA")
                for kind in ("", "-small")]
    (MAC / "openpcomm.icns").write_bytes(make_icon(*pictures))
    # The Finder uses the second picture of the file on a Retina display.
    normal, double = (draw_background(sys.argv[2], scale) for scale in (1, 2))
    double.encoderinfo = {"dpi": (144, 144), "compression": "tiff_lzw"}
    normal.save(MAC / "dmg/background.tiff", save_all=True, append_images=[double],
                dpi=(72, 72), compression="tiff_lzw")


if __name__ == "__main__":
    main()
