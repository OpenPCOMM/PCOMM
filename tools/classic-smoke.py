#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Run the program for the classic Mac OS in a simulator of mac-sdk.

  tools/classic-smoke.py SDK PROCESSOR PROGRAM PICTURE [--steps N]

  SDK        The sysroot macos-classic of clang-retro.
  PROCESSOR  "68k" or "ppc".
  PROGRAM    The MacBinary file.
  PICTURE    The .png file to write, with the windows of the program.
  N          The maximum number of processor instructions.

The simulator is not a Mac. It has the functions of the system that a program
of clang-retro uses, and a screen of 640 by 480. The script fails if the
program stops, if it gives incorrect data to the screen, or if it shows no
window. It needs the Python packages unicorn and pillow.
"""
import argparse
import pathlib
import re
import struct
import sys

from PIL import Image


def picture_screen(base):
    """Return the class of the screen that keeps a picture of each window.

    base: The class FakeScreen of the simulator.
    """
    class PictureScreen(base):
        """Counts the pixels as its base does, and keeps them."""
        pictures = {}
        last = None

        def __init__(self, fake):
            super().__init__(fake)
            PictureScreen.last = self

        def copy_bits(self, source, target, source_rect, target_rect):
            """Keep the pixels that go to a window. Only color pictures count."""
            super().copy_bits(source, target, source_rect, target_rect)
            address, row = struct.unpack(">Ih", bytes(self.uc.mem_read(source, 6)))
            if not row & 0x8000:
                return
            row &= 0x3FFF
            top, left, _, _ = self.rect(source + 6)
            t, l, b, r = self.rect(source_rect)
            to_top, to_left, _, _ = self.rect(target_rect)
            picture = self.pictures.setdefault(target, Image.new("RGB", (self.WIDTH, self.HEIGHT)))
            for y in range(b - t):
                line = bytes(self.uc.mem_read(address + (t - top + y) * row + (l - left) * 4, (r - l) * 4))
                picture.paste(Image.frombytes("RGB", (r - l, 1), line, "raw", "XRGB"), (to_left, to_top + y))

    return PictureScreen


def make_space(simulator):
    """Give the PowerPC simulator 64 MB. The program is too large for 32 MB.

    The code starts at 4 MB, thus it can have a maximum of 20 MB.

    simulator: The module simppc.
    """
    simulator.MEM_SIZE = 64 << 20
    simulator.DATA_AT = 0x01800000
    simulator.STACK_TOP = 0x03D00000
    simulator.STUBS = 0x03E00000
    simulator.TVECS = 0x03F00000
    simulator.RETURN = simulator.STUBS - 4
    simulator.THREAD_END = simulator.STUBS - 8
    simulator.BOOT = simulator.STUBS - 64
    start = simulator.PpcOS.__init__

    def start_with_space(self, uc):
        """Put the heap after the data of the program."""
        start(self, uc)
        self.top, self.heap_end = 0x01C00000, 0x03800000

    simulator.PpcOS.__init__ = start_with_space


def main():
    """Read the arguments, run the program and write the picture."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("sdk", type=pathlib.Path)
    parser.add_argument("processor", choices=["68k", "ppc"])
    parser.add_argument("program")
    parser.add_argument("picture")
    parser.add_argument("--steps", default="400000000")
    a = parser.parse_args()
    sys.path.insert(0, str(a.sdk / "tools"))
    options = ["--steps", a.steps, "--files", a.program]
    if a.processor == "ppc":
        import simppc as simulator
        make_space(simulator)
    else:
        import sim68k as simulator
        options = ["--cpu", "68020", "--os", "--exit-anywhere", "--mem", "32"] + options
    simulator.FakeScreen = picture_screen(simulator.FakeScreen)
    sys.argv = ["simulator"] + options
    end = None
    try:
        simulator.main()
    except SystemExit as stop:
        end = stop.code
    screen = simulator.FakeScreen.last
    print(f"end: {end}")
    if screen is None or not screen.pictures:
        sys.exit("error: the program shows no window")
    for number, picture in enumerate(screen.pictures.values()):
        name = pathlib.Path(a.picture)
        picture.save(name.with_stem(f"{name.stem}-{number}") if number else name)
    # A program with a window does not end before the last step.
    if screen.errors or (end and not re.search("did not (finish|reach)", str(end))):
        sys.exit("error: the program stopped")


if __name__ == "__main__":
    main()
