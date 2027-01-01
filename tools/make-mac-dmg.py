#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Make the disk image of the Mac program.

  tools/make-mac-dmg.py MAKE_DMG APP OUT.dmg

  MAKE_DMG  The script make-dmg.py of clang-retro/mfc. It writes the volume
            and the disk image.
  APP       The program, a directory with the name OpenPCOMM.app.
  OUT.dmg   The disk image to write.

The window of the disk image shows mac/dmg/background.tiff, the program and a
link to the Applications folder. The script adds the link, the background and
the Finder settings (.DS_Store), which make-dmg.py does not know. It needs the
Python packages in tools/mac-requirements.txt.
"""
import datetime
import importlib.util
import os
import pathlib
import plistlib
import shutil
import struct
import sys
import tempfile
import time
import types

from ds_store import DSStore
from mac_alias import (ALIAS_EJECTABLE_DISK, ALIAS_KIND_FILE, Alias, Bookmark, TargetInfo,
                       VolumeInfo)
from mac_alias import bookmark as marks

MAC = pathlib.Path(__file__).resolve().parent.parent / "mac"
VOLUME = "OpenPCOMM"
WINDOW = (660, 380)
TITLE_BAR = 22
ICON = 128
# The centers of the icons in the window.
PLACES = {"OpenPCOMM.app": (165, 210), "Applications": (495, 210)}
# The files that only the Finder uses. The names start with a dot, thus the
# Finder does not show them. Their places are outside the window.
BACKGROUND, VOLUME_ICON, SETTINGS = ".background.tiff", ".VolumeIcon.icns", ".DS_Store"
HIDDEN_PLACE = (165, 800)
EPOCH_1904 = datetime.datetime(1904, 1, 1, tzinfo=datetime.timezone.utc)
CUSTOM_ICON = 0x0400
# The properties of a file and of a disk image, as macOS writes them. Without
# them, macOS does not find the background.
FILE_PROPERTIES = bytes.fromhex("01000000000000000f000000000000000000000000000000")
VOLUME_PROPERTIES = bytes.fromhex("8100000001000000ef130000010000000000000000000000")
# The numbers of the disk image format.
BLOCK_TABLE, BLOCK_ENTRY = 204, 40
BLOCK_ZERO, BLOCK_IGNORED = 0, 2
PARTITION_IMAGE = 2


def load_make_dmg(path, now):
    """Return the module of make-dmg.py, with the additions of this script.

    path: The file make-dmg.py.
    now: The time of each file, in seconds since 1970.
    """
    spec = importlib.util.spec_from_file_location("make_dmg", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.time = types.SimpleNamespace(time=lambda: now)
    file_record, folder_record = module.file_record, module.folder_record

    def file_record_with_link(node, date):
        """Write the link to Applications as a symbolic link."""
        record = bytearray(file_record(node, date))
        if node.parent == 2 and node.name == "Applications":
            struct.pack_into(">H", record, 42, 0o120755)
            record[48:56] = b"slnkrhap"
        return bytes(record)

    def folder_record_with_icon(node, date):
        """Tell the Finder that the volume has an icon."""
        record = bytearray(folder_record(node, date))
        if node.cnid == 2:
            struct.pack_into(">H", record, 56, CUSTOM_ICON)
        return bytes(record)

    module.file_record = file_record_with_link
    module.folder_record = folder_record_with_icon
    return module


def in_current_form(image):
    """Return the disk image in the form that hdiutil of Apple writes now.

    make-dmg.py writes a form for Mac OS X 10.0, which macOS 26 does not open.
    The form of Apple has these differences for an image with one volume:
    - It has no resource fork, and its list of partitions is empty.
    - It is the image of a partition, not of a disk.
    - The checksum includes the empty blocks, thus their type is "zero".

    image: The disk image.
    """
    trailer = bytearray(image[-512:])
    data_length, fork_start, fork_length = struct.unpack_from(">QQQ", trailer, 32)
    start, length = struct.unpack_from(">QQ", trailer, 216)
    if fork_start != data_length or start != fork_start + fork_length:
        sys.exit("error: make-dmg.py changed the order of the parts")
    resources = plistlib.loads(image[start:start + length])
    volume, = resources["resource-fork"]["blkx"]
    blocks = bytearray(volume["Data"])
    for entry in range(BLOCK_TABLE, len(blocks), BLOCK_ENTRY):
        if struct.unpack_from(">I", blocks, entry)[0] == BLOCK_IGNORED:
            struct.pack_into(">I", blocks, entry, BLOCK_ZERO)
    volume["Data"] = bytes(blocks)
    resources["resource-fork"]["plst"] = [
        {"Attributes": "0x0050", "Data": bytes(1032), "ID": "0", "Name": ""}]
    table = plistlib.dumps(resources)
    struct.pack_into(">QQ", trailer, 40, 0, 0)
    struct.pack_into(">QQ", trailer, 216, data_length, len(table))
    struct.pack_into(">I", trailer, 488, PARTITION_IMAGE)
    return image[:data_length] + table + bytes(trailer)


def background_alias(cnid, date):
    """Return the alias of the background, for all versions of the Finder.

    cnid: The number of the file in the volume.
    date: The date of the volume and of the file.
    """
    volume = VolumeInfo(VOLUME, date, b"H+", ALIAS_EJECTABLE_DISK, 0, b"\0\0",
                        posix_path=f"/Volumes/{VOLUME}")
    target = TargetInfo(ALIAS_KIND_FILE, BACKGROUND, 2, cnid, date, b"\0" * 4, b"\0" * 4,
                        folder_name=VOLUME, carbon_path=f"{VOLUME}:{BACKGROUND}".encode(),
                        posix_path=f"/{BACKGROUND}")
    return Alias(volume=volume, target=target).to_bytes()


def background_bookmark(cnid, date):
    """Return the bookmark of the background, which new versions use first.

    cnid: The number of the file in the volume.
    date: The date of the volume and of the file.
    """
    return Bookmark([(1, {
        marks.kBookmarkPath: ["Volumes", VOLUME, BACKGROUND],
        marks.kBookmarkCNIDPath: [2, 2, cnid],
        marks.kBookmarkFileProperties: marks.Data(FILE_PROPERTIES),
        marks.kBookmarkFileCreationDate: date,
        marks.kBookmarkContainingFolder: 1,
        marks.kBookmarkVolumePath: f"/Volumes/{VOLUME}",
        marks.kBookmarkVolumeIsRoot: False,
        marks.kBookmarkVolumeURL: marks.URL(f"file:///Volumes/{VOLUME}/"),
        marks.kBookmarkVolumeName: VOLUME,
        marks.kBookmarkVolumeCreationDate: date,
        marks.kBookmarkVolumeProperties: marks.Data(VOLUME_PROPERTIES),
    })])


def write_settings(path, cnid, date):
    """Write the .DS_Store file, which has the settings of the window.

    path: The file to write.
    cnid: The number of the background in the volume.
    date: The date of the volume and of the background.
    """
    width, height = WINDOW
    left, top = 200, 120
    alias = background_alias(cnid, date)
    with DSStore.open(str(path), "w+") as store:
        window = store["."]
        window["vSrn"] = ("long", 1)
        # Mac OS X 10.6 and later.
        window["bwsp"] = {
            "WindowBounds": f"{{{{{left}, {top}}}, {{{width}, {height + TITLE_BAR}}}}}",
            "ShowStatusBar": False, "ShowToolbar": False, "ShowTabView": False,
            "ShowPathbar": False, "ShowSidebar": False, "ContainerShowSidebar": False,
            "PreviewPaneVisibility": False, "SidebarWidth": 0}
        window["icvp"] = {
            "viewOptionsVersion": 1, "backgroundType": 2, "backgroundImageAlias": alias,
            "backgroundColorRed": 1.0, "backgroundColorGreen": 1.0, "backgroundColorBlue": 1.0,
            "gridOffsetX": 0.0, "gridOffsetY": 0.0, "gridSpacing": 100.0,
            "arrangeBy": "none", "showIconPreview": False, "showItemInfo": False,
            "labelOnBottom": True, "textSize": 13.0, "iconSize": float(ICON),
            "scrollPositionX": 0.0, "scrollPositionY": 0.0}
        window["pBBk"] = background_bookmark(cnid, date)
        # Mac OS X 10.4 and 10.5.
        window["fwi0"] = ("blob", struct.pack(">4H4s4x", top, left, top + height, left + width,
                                              b"icnv"))
        window["icvo"] = ("blob", struct.pack(">4s4H4s4s4x", b"icv4", ICON, 0, 0, 0, b"none",
                                              b"botm"))
        window["icvt"] = ("shor", 13)
        window["BKGD"] = ("blob", struct.pack(">4sI4x", b"PctB", len(alias)))
        window["pict"] = ("blob", alias)
        for name, place in PLACES.items():
            store[name]["Iloc"] = place
        for name in (BACKGROUND, VOLUME_ICON):
            store[name]["Iloc"] = HIDDEN_PLACE


def main():
    """Read the arguments and write the disk image."""
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    make_dmg, app, out = map(pathlib.Path, sys.argv[1:])
    now = int(os.environ.get("SOURCE_DATE_EPOCH", time.time()))
    module = load_make_dmg(make_dmg, now)
    date = EPOCH_1904 + datetime.timedelta(seconds=module.hfs_time(now))
    with tempfile.TemporaryDirectory() as temp:
        root = pathlib.Path(temp)
        shutil.copytree(app, root / "OpenPCOMM.app", symlinks=True)
        # A symbolic link in HFS+ is a file that contains its target.
        (root / "Applications").write_bytes(b"/Applications")
        shutil.copy(MAC / "dmg/background.tiff", root / BACKGROUND)
        shutil.copy(MAC / "openpcomm.icns", root / VOLUME_ICON)
        # The settings contain the number of the background. The number does
        # not change when the settings file gets its contents.
        (root / SETTINGS).touch()
        nodes, _ = module.scan(str(root), VOLUME)
        cnid = next(node.cnid for node in nodes if node.name == BACKGROUND)
        write_settings(root / SETTINGS, cnid, date)
        image = module.build_udif(module.build_volume(str(root), VOLUME), False)
        out.write_bytes(in_current_form(image))


if __name__ == "__main__":
    main()
