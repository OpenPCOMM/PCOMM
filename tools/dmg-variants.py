#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Temporary: find the form of a disk image that the Mac opens.

  tools/dmg-variants.py IMAGE.dmg

The script prints the form of an image of hdiutil, then tries each variant of
IMAGE.dmg. It puts the first correct variant in the place of IMAGE.dmg.
"""
import itertools
import pathlib
import plistlib
import struct
import subprocess
import sys
import tempfile


def run(*command):
    """Run a command. Return its result and the last line of its output."""
    done = subprocess.run(command, capture_output=True, text=True, timeout=60)
    lines = (done.stdout + done.stderr).strip().splitlines()
    return done.returncode, lines[-1] if lines else ""


def parts(image):
    """Return the trailer and the property list of an image."""
    trailer = image[-512:]
    start, length = struct.unpack_from(">QQ", trailer, 216)
    return bytearray(trailer), plistlib.loads(image[start:start + length])


def show(name, image):
    """Print the form of an image."""
    trailer, table = parts(image)
    print(f"{name}: numbers {struct.unpack_from('>4sIIIQQQQQII', trailer)}, "
          f"variant {struct.unpack_from('>IQ', trailer, 488)}")
    print("  trailer", trailer.hex())
    for kind, items in table["resource-fork"].items():
        for item in items:
            data = item["Data"]
            print(f"  {kind}: {({k: v for k, v in item.items() if k != 'Data'})} {len(data)} bytes")
            print("   ", data[:204].hex() if kind == "blkx" else data[:200].hex(), "strings", bytes(c for c in data if 32 <= c < 127)[:80])
            if kind == "blkx":
                kinds = [struct.unpack_from(">I", data, at)[0] for at in range(204, len(data), 40)]
                print("    chunks", [hex(k) for k in sorted(set(kinds))], len(kinds))


def main():
    """Make the variants and try them."""
    path = pathlib.Path(sys.argv[1])
    image = path.read_bytes()
    found = None
    with tempfile.TemporaryDirectory() as temp:
        temp = pathlib.Path(temp)
        folder = temp / "folder"
        folder.mkdir()
        (folder / "file").write_bytes(b"text" * 9999)
        for layout in ("NONE", "SPUD"):
            out = temp / f"{layout}.dmg"
            print(run("hdiutil", "create", "-layout", layout, "-fs", "HFS+", "-format", "UDZO",
                      "-srcfolder", str(folder), str(out)))
            if out.exists():
                show(layout, out.read_bytes())
        show("ours", image)
        names = ("whole disk (Apple_HFS : 0)", "whole disk (unknown partition : 0)")
        for variant, number, zero, name in itertools.product((1, 2), ("0", "-1"), (2, 0), names):
            trailer, table = parts(image)
            length = struct.unpack_from(">Q", trailer, 32)[0]
            block = table["resource-fork"]["blkx"][0]
            data = bytearray(block["Data"])
            for at in range(204, len(data), 40):
                if struct.unpack_from(">I", data, at)[0] == 2:
                    struct.pack_into(">I", data, at, zero)
            block.update(Data=bytes(data), ID=number, Name=name, CFName=name)
            text = plistlib.dumps(table)
            struct.pack_into(">I", trailer, 488, variant)
            struct.pack_into(">QQ", trailer, 216, length, len(text))
            test = temp / "test.dmg"
            test.write_bytes(image[:length] + text + bytes(trailer))
            info, verify = run("hdiutil", "imageinfo", str(test)), run("hdiutil", "verify", str(test))
            print(f"variant {variant} id {number} zero {zero} {name}: info {info[0]}, verify {verify}")
            if found is None and info[0] == 0 and verify[0] == 0:
                found = test.read_bytes()
    if found:
        path.write_bytes(found)


if __name__ == "__main__":
    main()
