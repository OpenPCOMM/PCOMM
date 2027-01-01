#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Temporary: find the settings with which the Finder shows the background.

  tools/background-variants.py IMAGE.dmg MAKE_DMG OUT
"""
import importlib.util
import os
import pathlib
import pprint
import shutil
import subprocess
import sys
import tempfile
import time

from mac_alias import Alias, Bookmark
from mac_alias import bookmark as marks

spec = importlib.util.spec_from_file_location("make", pathlib.Path(__file__).with_name("make-mac-dmg.py"))
make = importlib.util.module_from_spec(spec)
spec.loader.exec_module(make)
VOLUME = "/Volumes/OpenPCOMM"
os.environ["SOURCE_DATE_EPOCH"] = "1798761600"


def run(*command):
    """Run a command and print what it writes."""
    done = subprocess.run(command, capture_output=True, text=True, timeout=90)
    print(" ".join(command)[:150], done.returncode, (done.stdout + done.stderr)[-300:])


def build(app, make_dmg, out):
    """Make a disk image with the functions as they are now."""
    sys.argv = ["x", str(make_dmg), str(app), str(out)]
    make.main()


def attach(image):
    """Open an image."""
    run("hdiutil", "attach", "-quiet", "-noautoopen", str(image))


def detach():
    """Remove the image."""
    run("osascript", "-e", 'tell application "Finder" to close every window')
    run("hdiutil", "detach", "-quiet", "-force", VOLUME)


def main():
    """Make the variants and take a picture of each."""
    image, make_dmg, out = map(pathlib.Path, sys.argv[1:])
    out.mkdir(exist_ok=True)
    temp = pathlib.Path(tempfile.mkdtemp())
    attach(image)
    shutil.copytree(VOLUME + "/OpenPCOMM.app", temp / "OpenPCOMM.app", symlinks=True)
    detach()
    app = temp / "OpenPCOMM.app"
    real = {}
    alias, bookmark = make.background_alias, make.background_bookmark

    def show(name, value):
        """Print a value and keep it."""
        real[name] = value
        print("==", name)
        pprint.pprint(vars(value) if hasattr(value, "__dict__") else value, width=150)
        for part in ("volume", "target"):
            if hasattr(value, part):
                pprint.pprint(vars(getattr(value, part)), width=150)

    def our_alias(*a):
        """Print our alias."""
        data = alias(*a)
        show("our alias", Alias.from_bytes(data))
        return data

    def our_bookmark(*a):
        """Print our bookmark."""
        show("our bookmark", bookmark(*a))
        return real["our bookmark"]

    make.background_alias, make.background_bookmark = our_alias, our_bookmark
    build(app, make_dmg, temp / "ours.dmg")
    attach(temp / "ours.dmg")
    picture = VOLUME + "/" + make.BACKGROUND
    run("sips", "-g", "all", picture)
    run("ls", "-lai", VOLUME)
    show("mac alias", Alias.for_file(picture))
    show("mac bookmark", Bookmark.for_file(picture))
    detach()

    mac_alias_bytes = real["mac alias"].to_bytes()
    full = dict(real["mac bookmark"].tocs[0][1])
    mine = dict(real["our bookmark"].tocs[0][1])
    with_properties = dict(mine)
    for key in (marks.kBookmarkFileProperties, marks.kBookmarkVolumeProperties):
        if key in full:
            with_properties[key] = full[key]
    variants = {
        "1-mac-both": (lambda *a: mac_alias_bytes, lambda *a: real["mac bookmark"]),
        "2-mac-bookmark": (alias, lambda *a: real["mac bookmark"]),
        "3-mac-alias-our-bookmark": (lambda *a: mac_alias_bytes, bookmark),
        "4-properties": (alias, lambda *a: Bookmark([(1, with_properties)])),
        "5-our-alias-only": (alias, None),
        "6-mac-alias-only": (lambda *a: mac_alias_bytes, None),
    }
    write = make.write_settings
    for name, (one, two) in variants.items():
        make.background_alias = one
        make.background_bookmark = two or bookmark

        def settings(path, cnid, date, two=two):
            """Write the settings, without the bookmark if there is none."""
            write(path, cnid, date)
            if two is None:
                with make.DSStore.open(str(path), "r+") as store:
                    del store["."]["pBBk"]

        make.write_settings = settings
        try:
            build(app, make_dmg, temp / f"{name}.dmg")
            attach(temp / f"{name}.dmg")
            run("open", VOLUME)
            time.sleep(4)
            run("screencapture", "-x", str(out / f"{name}.png"))
        except Exception as error:  # Try the other variants.
            print(name, repr(error))
        detach()


if __name__ == "__main__":
    main()
