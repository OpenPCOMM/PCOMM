#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Make one MacBinary file from the two programs for the classic Mac OS.

  tools/make-mac-classic.py SDK VERSION 68K PPC ICON.icns OUT.bin

  SDK        The sysroot macos-classic of clang-retro.
  VERSION    The version of the program, for example 0.1.0.
  68K, PPC   The MacBinary files for the two processors.
  ICON.icns  The icon.
  OUT.bin    The MacBinary file to write. It operates on both processors.

The script also gives the program its icon and its version in the Finder. It
needs Pillow.
"""
import pathlib
import struct
import subprocess
import sys
import tempfile

from PIL import Image

CREATOR = b"OPCM"
ID = 128
HAS_BUNDLE = 0x20
# The color types and the black and white types of each icon size.
ICON_TYPES = {32: (b"icl8", b"ICN#"), 16: (b"ics8", b"ics#")}


def system_palette():
    """Return the 256 colors of the Mac, as a flat list for Pillow."""
    steps = (255, 204, 153, 102, 51, 0)
    colors = [(r, g, b) for r in steps for g in steps for b in steps][:-1]
    ramp = [level * 17 for level in range(14, 0, -1) if level % 3]
    for channel in range(3):
        colors += [tuple(level if c == channel else 0 for c in range(3)) for level in ramp]
    colors += [(level,) * 3 for level in ramp] + [(0, 0, 0)]
    return [value for color in colors for value in color]


def icon_resources(icon):
    """Return the resources of the icon.

    icon: The .icns file.
    """
    palette = Image.new("P", (1, 1))
    palette.putpalette(system_palette())
    out = []
    for size, (color_type, mono_type) in ICON_TYPES.items():
        picture = Image.open(icon).icns.getimage((size, size, 1)).convert("RGBA")
        mask = picture.getchannel("A").point(lambda a: 255 * (a > 127)).convert("1", dither=Image.Dither.NONE)
        flat = Image.new("RGB", (size, size), "white")
        flat.paste(picture, mask=picture.getchannel("A"))
        color = flat.quantize(palette=palette, dither=Image.Dither.NONE)
        # Black is 1 in a black and white icon of the Mac. The eyes stay white.
        mono = flat.convert("L").point(lambda v: 255 * (30 < v < 110)).convert("1", dither=Image.Dither.NONE)
        out += [(color_type, ID, color.tobytes()), (mono_type, ID, mono.tobytes() + mask.tobytes())]
    return out


def finder_resources(version):
    """Return the resources that connect the icon and the version to the file.

    version: The version, with two or three numbers.
    """
    def text(value):
        """Return a text with its length in the first byte."""
        return bytes([len(value)]) + value.encode("mac_roman")

    numbers = [int(part) for part in version.split(".")] + [0, 0]
    bundle = CREATOR + struct.pack(">HH", 0, 1)
    for kind in (b"ICN#", b"FREF"):
        bundle += kind + struct.pack(">HHH", 0, 0, ID)
    return [(b"BNDL", ID, bundle), (b"FREF", ID, b"APPL" + struct.pack(">HB", 0, 0)),
            (CREATOR, 0, text("OpenPCOMM " + version)),
            (b"vers", 1, struct.pack(">BBBBH", int(str(numbers[0]), 16), numbers[1] << 4 | numbers[2], 0x80, 0, 0)
             + text(version) + text("OpenPCOMM " + version))]


def main():
    """Read the arguments and write the file."""
    if len(sys.argv) != 7:
        sys.exit(__doc__)
    sdk, version, m68k, ppc, icon, out = sys.argv[1:]
    link = pathlib.Path(sdk) / "tools/link"
    sys.path.insert(0, str(link))
    import macres
    with tempfile.TemporaryDirectory() as temp:
        fat = pathlib.Path(temp) / "fat.bin"
        subprocess.run([sys.executable, link / "fatlink.py", "-o", fat, "--name", "OpenPCOMM", m68k, ppc], check=True)
        name, kind, _, data, resources = macres.read_macbinary(fat.read_bytes())
    fork = macres.resource_fork(macres.read_resource_fork(resources) + icon_resources(icon)
                                + finder_resources(version))
    blob = bytearray(macres.macbinary(name, kind, CREATOR, data, fork))
    # The Finder reads the icon only if the file has this flag.
    blob[73] |= HAS_BUNDLE
    struct.pack_into(">H", blob, 124, macres.crc16_xmodem(blob[:124]))
    pathlib.Path(out).write_bytes(blob)


if __name__ == "__main__":
    main()
