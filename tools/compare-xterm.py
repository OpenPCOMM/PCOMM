#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Compare the VT screen with xterm while vttest runs.

    tools/compare-xterm.py [--machine NAME] REPLAY VTTEST [ITEM...]

REPLAY is the program build/linux/core/replay. VTTEST is the program vttest.
Each ITEM is a number of the main menu, or a path such as 11.1.2. The script
opens all menus below it, and presses Return at each other screen. Our
program answers the questions of vttest. xterm gets the same bytes. The
script compares the characters, the cursor and the answers at each screen. It
needs an X display, for example from Xvfb.
"""
import argparse
import difflib
import fcntl
import os
import pty
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
from concurrent.futures import ThreadPoolExecutor

# The names of menus that wait for keys of the user, or that change the
# window of xterm. The tests in core/tests have the codes of the keys.
SKIP = re.compile(r"keyboard|keys|mouse|window|printer|known bugs|locator|modify|log|speed|hex|trace|setup|graphics|"
                  r"tektronix|sixel|regis|screen-display|exit|font", re.I)
# The program that runs in xterm: it copies bytes between the two sides.
RELAY = """
import os, select, socket, sys, termios, tty
tty.setraw(0)
link = socket.socket(socket.AF_UNIX); link.connect(sys.argv[1])
while True:
    for source in select.select([0, link], [], [])[0]:
        data = os.read(0, 4096) if source == 0 else link.recv(65536)
        if not data: sys.exit()
        link.sendall(data) if source == 0 else os.write(1, data)
"""


DEVICE = re.compile(rb"(\x1b\[\?\d+);[\d;]*c")
# The status report shows where the answers end.
CURSOR = b"\x1b[6n\x1b[5n"
CURSOR_ANSWER = re.compile(rb"(?:\x1b\[|\x9b)(\d+);(\d+)R(?:\x1b\[|\x9b)0n$")


class Xterm:
    """A running xterm that gets its bytes from this script."""

    def __init__(self, folder, machine):
        """Start xterm and wait until it is ready."""
        self.printed = os.path.join(folder, "printed")
        path = os.path.join(folder, "link")
        server = socket.socket(socket.AF_UNIX)
        server.bind(path)
        server.listen()
        level = re.sub(r"\D", "", machine) or "420"
        settings = {"decTerminalID": level, "c132": "true", "utf8": "1", "printAttributes": "0",
                    "printerAutoClose": "true", "printerCommand": f"cat > {self.printed}.new; mv {self.printed}.new {self.printed}",
                    "eightBitOutput": "true", "scrollBar": "false", "allowWindowOps": "true", "internalBorder": "0",
                    "font": "5x8", "initialFont": "", "fontDoublesize": "true", "answerbackString": ""}
        command = ["xterm", "-geometry", "80x24"]
        for name, value in settings.items():
            command += ["-xrm", f"*{name}: {value}"]
        self.process = subprocess.Popen(command + ["-e", sys.executable, "-c", RELAY, path], stderr=subprocess.DEVNULL)
        server.settimeout(10)
        self.link, _ = server.accept()

    def feed(self, data, question):
        """Give bytes to xterm and return its answers, its cursor and its rows.

        question is the text that asks for the cursor.
        """
        # Print the full screen, and not only the scroll area.
        self.link.sendall(data + question.replace(CURSOR, b"\x1b[?19h\x1b[0i" + CURSOR))
        answers = b""
        while not (end := CURSOR_ANSWER.search(answers)):
            if not select.select([self.link], [], [], 10)[0]:
                raise TimeoutError("xterm does not answer")
            answers += self.link.recv(65536)
        while not os.path.exists(self.printed):
            time.sleep(0.005)
        with open(self.printed, encoding="utf-8", errors="replace") as page:
            rows = page.read().replace("\f", "").replace("\r", "").split("\n")
        os.unlink(self.printed)
        return answers[:end.start()], (int(end[1]), int(end[2])), [row.rstrip() for row in rows]

    def close(self):
        """Stop xterm."""
        self.link.close()
        self.process.terminate()
        self.process.wait()


class Terminal:
    """Our terminal."""

    def __init__(self, program, machine):
        """Start the program. The host echoes and uses the binary mode."""
        self.process = subprocess.Popen([program, "--display", "vt", "--machine", machine, "--input", "steps"],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.step(bytes([255, 251, 1, 255, 251, 0, 255, 253, 0]))

    def feed(self, data):
        """Give bytes to the terminal and return its answers and its rows."""
        return self.step(data.replace(bytes([255]), bytes([255, 255])))

    def step(self, data):
        """Give bytes with their Telnet commands to the terminal."""
        self.process.stdin.write(f"host {data.hex()}\n")
        self.process.stdin.flush()
        read = self.process.stdout.readline
        size = read().split()[1:]
        self.cursor = [int(number) for number in read().split()[1:]]
        answers = bytes.fromhex(read().removeprefix("output"))
        rows = [read().rstrip("\n").rstrip() for _ in range(int(size[0]))]
        return answers, rows

    def close(self):
        """Stop the program."""
        self.process.stdin.close()
        self.process.wait()


class Vttest:
    """A running vttest with its two terminals."""

    def __init__(self, options):
        """Start all programs."""
        self.folder = tempfile.mkdtemp()
        self.ours = Terminal(options.replay, options.machine)
        self.xterm = Xterm(self.folder, options.machine)
        self.pid, self.terminal = pty.fork()
        if self.pid == 0:
            fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
            os.environ.update(TERM=options.machine.lower(), LC_ALL="C.UTF-8", LANG="C.UTF-8")
            os.execvp(options.vttest, [options.vttest, "24x80.132"])
        self.rows, self.screens, self.lines, self.vt52 = [], 0, [], False
        self.seen = []  # The titles of the menus that were open.

    def waits(self):
        """Return true if vttest waits for input: it is in read() on its terminal."""
        try:
            with open(f"/proc/{self.pid}/syscall", encoding="ascii") as call:
                return call.read().startswith("0 0x0 ")
        except OSError:
            return True

    def settle(self, where):
        """Move the data of vttest until it waits for a key. Compare the screens."""
        quiet, end = 0, time.monotonic() + 40
        data = answers = b""
        while quiet < 3 and time.monotonic() < end:
            if select.select([self.terminal], [], [], 0.01)[0]:
                quiet = 0
                try:
                    part = os.read(self.terminal, 65536)
                except OSError:
                    return False
                answer, self.rows = self.ours.feed(part)
                if answer:
                    os.write(self.terminal, answer)
                data += part
                answers += answer
            else:
                quiet = quiet + 1 if self.waits() else 0
        if data:
            self.compare(where, data, answers)
        return True

    def compare(self, where, data, answers):
        """Give the same data to xterm and keep the differences."""
        self.screens += 1
        for mode in re.findall(rb"\x1b(<|\[\?2l)", data):
            self.vt52 = mode != b"<"
        question = CURSOR
        if self.vt52:
            # This mode does not have the question, and its start moves the cursor.
            question = b"\x1b<" + CURSOR + b"\x1b[?2l\x1bY" + bytes(31 + place for place in self.ours.cursor)
        other_answers, cursor, rows = self.xterm.feed(data, question)
        found = CURSOR_ANSWER.search(self.ours.feed(question)[0])
        own_cursor = (int(found[1]), int(found[2]))
        rows += [""] * (len(self.rows) - len(rows))
        found = [f"    {line}" for line in difflib.unified_diff(rows[:len(self.rows)], self.rows, "xterm", "ours", "", "",
                                                               0, "") if line[:3] not in ("---", "+++")]
        if cursor != own_cursor:
            found.append(f"    cursor: xterm {cursor}, ours {own_cursor}")
        # The features after the level are different in the two programs.
        if DEVICE.sub(rb"\1c", other_answers) != DEVICE.sub(rb"\1c", answers):
            found += [f"    answer: xterm {other_answers!r}", f"            ours  {answers!r}"]
        if found:
            title = next((row.strip() for row in self.rows if row.strip()), "")
            self.lines += [f"  {where}: {title}"] + found

    def press(self, text, where):
        """Send the keys of the user."""
        os.write(self.terminal, text.encode())
        return self.settle(where)

    def menu(self):
        """Return the items of the menu on the screen, or None."""
        text = "\n".join(self.rows)
        if "Enter choice number" not in text:
            return None
        return dict(re.findall(r"^ +(\d+)\. (.*)$", text, re.M))

    def open(self, number, where, above=()):
        """Open one item and all items below it. Come back to the same menu.

        above has the titles of the menus from the main menu to this one.
        """
        above += (self.rows[:3],)
        alive = self.press(number + "\r", where)
        for _ in range(60):
            if not alive:
                return
            items, title = self.menu(), self.rows[:3]
            if items is not None and title in above:
                return  # Some items go back more than one menu.
            if items is None:
                alive = self.press("\r", where)
                continue
            if title not in self.seen:
                self.seen.append(title)
                for item, name in items.items():
                    if item != "0" and not SKIP.search(name) and self.rows[:3] == title:
                        self.open(item, f"{where}.{item}", above)
            if self.rows[:3] == title:
                alive = self.press("0\r", where)
        self.lines.append(f"  {where}: the script found no end")

    def close(self):
        """Stop all programs."""
        os.kill(self.pid, 9)
        os.waitpid(self.pid, 0)
        self.ours.close()
        self.xterm.close()
        shutil.rmtree(self.folder)


def run(options, item):
    """Do one item of the main menu. Return the text to print."""
    test = Vttest(options)
    try:
        test.settle("start")
        *menus, last = item.split(".")
        for number in menus:
            test.press(number + "\r", item)
        test.open(last, item)
    except (TimeoutError, OSError, IndexError) as error:
        test.lines.append(f"  the test stopped: {error!r}")
    finally:
        test.close()
    return "\n".join([f"{'DIFF' if test.lines else 'SAME'}  item {item}: {test.screens} screens"] + test.lines)


def main():
    """Compare all items at the same time. The exit code is 1 for a difference."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--machine", default="VT220")
    parser.add_argument("replay")
    parser.add_argument("vttest")
    parser.add_argument("items", nargs="*", default=["1", "2", "3", "4", "6", "7", "8", "10", "11"])
    options = parser.parse_args()
    with ThreadPoolExecutor(6) as pool:
        results = list(pool.map(lambda item: run(options, item), options.items))
    print("\n".join(results))
    sys.exit(any(result.startswith("DIFF") for result in results))


if __name__ == "__main__":
    main()
