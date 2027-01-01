#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""A FreeDOS computer with a network card, in QEMU, for tests.

The module has the class DosMachine. A test starts programs with it, presses
keys and reads the text on the screen. Refer to docs/dos-details.md.
"""
import hashlib
import json
import pathlib
import shutil
import socket
import struct
import subprocess
import time
import urllib.request
import zipfile

MIRROR = "https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/"
# The files of the computer: the URL, the SHA-256, and the member to extract.
FILES = {
    "freedos.img": (
        MIRROR + "distributions/1.3/official/FD13-LiteUSB.zip",
        "64a934585087ccd91a18c55e20ee01f5f6762be712eeaa5f456be543778f9f7e",
        "FD13LITE.img",
    ),
    "ne2000.com": (
        MIRROR + "repositories/1.3/net/crynwr.zip",
        "fd18758586d3efa7cf9cd9a69f3b61a79f2d5d5f46a97cc781a66bd28a5b5ec2",
        "DRIVERS/CRYNWR/NE2000.COM",
    ),
    "ctmouse.exe": (
        MIRROR + "repositories/1.3/base/ctmouse.zip",
        "a891124cd5b13e8141778fcae718f3b2667b0a49727ce92b782ab11a8c4bb63a",
        "BIN/CTMOUSE.EXE",
    ),
}
PARTITION = 32256  # The first partition of the disk image, in bytes.
TEXT_MEMORY = 0xB8000
BIOS_DATA = 0x400


def fetch(directory):
    """Download the files of the computer that are not in the directory.

    directory: The directory that keeps the files.
    """
    directory.mkdir(parents=True, exist_ok=True)
    for name, (url, digest, member) in FILES.items():
        path = directory / name
        if path.exists():
            continue
        archive = directory / "download.zip"
        with urllib.request.urlopen(url, timeout=120) as source, open(archive, "wb") as target:
            shutil.copyfileobj(source, target)
        found = hashlib.sha256(archive.read_bytes()).hexdigest()
        if found != digest:
            raise RuntimeError(f"{url} has the SHA-256 {found}")
        with zipfile.ZipFile(archive) as content:
            path.write_bytes(content.read(member))
        archive.unlink()


class DosMachine:
    """A computer that runs one batch file. Use it in a `with` statement."""

    def __init__(self, files, work, commands, programs, memory=8, network=True):
        """Prepare the disk.

        files:    The directory that fetch() filled.
        work:     An empty directory for the disk.
        commands: The lines of the batch file, after the start of the drivers.
        programs: The files for drive C: the DOS name and the local path.
        memory:   The size of the memory in MB.
        network:  False to start without the packet driver.
        """
        self.work = pathlib.Path(work)
        self.memory = memory
        self.disk = self.work / "disk.img"
        shutil.copyfile(files / "freedos.img", self.disk)
        drivers = ["CTMOUSE"] + (["NE2000 0x60 10 0x300"] if network else [])
        batch = ["@ECHO OFF", "PATH C:\\;C:\\FREEDOS\\BIN", *drivers, *commands]
        config = ["DOS=HIGH", "FILES=40", "DEVICE=C:\\FREEDOS\\BIN\\HIMEMX.EXE",
                  "SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P=C:\\RUN.BAT"]
        self.write("RUN.BAT", batch)
        self.write("FDCONFIG.SYS", config)
        for name, path in {"NE2000.COM": files / "ne2000.com", "CTMOUSE.EXE": files / "ctmouse.exe", **programs}.items():
            self.copy_in(path, name)
        self.process = self.qmp = None

    def mtools(self, command, *arguments):
        """Run a command of mtools on drive C."""
        subprocess.run([command, "-i", f"{self.disk}@@{PARTITION}", *map(str, arguments)], check=True,
                       env={"MTOOLS_SKIP_CHECK": "1", "PATH": "/usr/bin:/bin"}, stdout=subprocess.DEVNULL)

    def write(self, name, lines):
        """Write a text file on drive C."""
        path = self.work / "file.tmp"
        path.write_bytes("".join(line + "\r\n" for line in lines).encode("cp437"))
        self.copy_in(path, name)

    def copy_in(self, path, name):
        """Copy a local file to drive C."""
        self.mtools("mcopy", "-o", path, f"::/{name}")

    def copy_out(self, name, path):
        """Copy a file from drive C. The computer must be off."""
        self.mtools("mcopy", "-o", f"::/{name}", path)

    def __enter__(self):
        port = self.work / "qmp"
        self.process = subprocess.Popen([
            "qemu-system-i386", "-cpu", "486", "-m", str(self.memory), "-display", "none", "-vga", "cirrus",
            "-drive", f"file={self.disk},format=raw,if=ide", "-netdev", "user,id=n0",
            "-device", "ne2k_isa,netdev=n0,iobase=0x300,irq=10", "-qmp", f"unix:{port},server=on,wait=off"])
        deadline = time.monotonic() + 20
        while True:
            self.qmp = socket.socket(socket.AF_UNIX)
            try:
                self.qmp.connect(str(port))
                break
            except OSError:
                self.qmp.close()
                if time.monotonic() > deadline:
                    raise
                time.sleep(0.1)
        self.replies = self.qmp.makefile("r")
        self.replies.readline()
        self.call("qmp_capabilities")
        return self

    def __exit__(self, *_):
        self.qmp.close()
        self.process.kill()
        self.process.wait()

    def call(self, command, **arguments):
        """Do a QMP command and return its result."""
        self.qmp.sendall(json.dumps({"execute": command, "arguments": arguments}).encode())
        while True:
            reply = json.loads(self.replies.readline())
            if "error" in reply:
                raise RuntimeError(reply["error"])
            if "return" in reply:
                return reply["return"]

    def read_memory(self, address, size):
        """Return bytes of the memory."""
        path = self.work / "memory"
        self.call("pmemsave", val=address, size=size, filename=str(path))
        return path.read_bytes()

    def screen_size(self):
        """Return the number of rows and columns of the text mode."""
        data = self.read_memory(BIOS_DATA, 0x100)
        return data[0x84] + 1, struct.unpack_from("<H", data, 0x4A)[0]

    def text(self):
        """Return the rows of the screen."""
        rows, columns = self.screen_size()
        characters = self.read_memory(TEXT_MEMORY, rows * columns * 2)[::2].decode("cp437")
        return [characters[i * columns:(i + 1) * columns].replace("\0", " ").rstrip() for i in range(rows)]

    def wait_for(self, text, timeout=60):
        """Wait until a text is on the screen. Return the rows."""
        deadline = time.monotonic() + timeout
        while True:
            rows = self.text()
            if any(text in row for row in rows):
                return rows
            if time.monotonic() > deadline or self.process.poll() is not None:
                raise TimeoutError(f"{text!r} is not on the screen:\n" + "\n".join(rows))
            time.sleep(0.2)

    def press(self, *keys):
        """Press keys one after the other. A name such as "shift-f1" has keys to press together."""
        for combination in keys:
            codes = [{"type": "qcode", "data": key} for key in combination.split("-")]
            self.call("send-key", keys=codes, **{"hold-time": 80})
            time.sleep(0.2)

    def type(self, text):
        """Type letters without accents, digits and the characters of SPECIAL."""
        special = {" ": "spc", ".": "dot", "-": "minus", "/": "slash", ",": "comma"}
        for character in text:
            code = special.get(character, character.lower())
            codes = [{"type": "qcode", "data": code}]
            if character.isupper():
                codes.insert(0, {"type": "qcode", "data": "shift"})
            self.call("send-key", keys=codes, **{"hold-time": 40})
            time.sleep(0.1)

    def click(self, row, column, button="left"):
        """Move the mouse to a cell and press a button."""
        # A PS/2 mouse is relative: go to the top left corner first.
        def move(x, y):
            self.call("input-send-event", events=[{"type": "rel", "data": {"axis": axis, "value": value}}
                                                   for axis, value in (("x", x), ("y", y))])
            time.sleep(0.02)
        for _ in range(20):
            move(-100, -100)
        for _ in range(column * 2):
            move(4, 0)
        for _ in range(row):
            move(0, 8)
        for down in (True, False):
            self.call("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": button}}])
            time.sleep(0.15)

    def picture(self, path):
        """Save a picture of the screen as PNG."""
        self.call("screendump", filename=str(path), format="png")
