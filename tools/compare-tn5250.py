#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Compare the 5250 screen with tn5250, a different 5250 program.

    tools/compare-tn5250.py REPLAY TN5250 SCRIPT...

REPLAY is the program build/linux/core/replay. TN5250 is the program tn5250
with its text interface. Each SCRIPT is a host script from
core/tests/data/hosts. The script gives the same records and the same keys
to the two programs. It compares the characters, the cursor and the records
for the host after each step. It needs the Python package pyte.
"""
import os
import pty
import re
import select
import socket
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from fcntl import ioctl
from termios import TIOCSWINSZ

import pyte

IAC, EOR = 255, 239
# The start of a host with records: DO and WILL for each option.
NEGOTIATION = bytes([IAC, 253, 24, IAC, 253, 25, IAC, 251, 25, IAC, 253, 0, IAC, 251, 0])
# The bytes that tn5250 reads from its terminal for each key.
KEYS = {"Enter": "\r", "Tab": "\t", "FieldExit": "\x0b", "Reset": "\x12", "RollUp": "\x06", "RollDown": "\x15",
        "Insert": "\x1bI", "NewLine": "\x1b\r", "Down": "\x1b[B", "Up": "\x1b[A", "Left": "\x1b[D", "Right": "\x1b[C",
        "Help": "\x1bH", "FieldMinus": "\x1bM", "FieldPlus": "\x18", "Pf3": "\x1b3", "Pf4": "\x1b4", "Pf12": "\x1b="}


def without_opcode(data):
    """Remove the operation codes. tn5250 sends the code of a different operation."""
    return re.sub(rb"(\x12\xa0\x00\x00\x04..).", rb"\1", data, flags=re.S)


def parse(text):
    """Read bytes from the notation of the host scripts."""
    out = bytearray()
    for part in re.findall(r'"[^"]*"|\S+', text):
        out += part[1:-1].encode("cp037") if part[0] == '"' else bytes.fromhex(part)
    return bytes(out)


def record(text):
    """Make a record with its header and with the bytes that Telnet adds."""
    data = parse(text)
    body = struct.pack(">HHHBBB", len(data) + 9, 0x12A0, 0, 4, 0, 0) + data
    return body.replace(b"\xff", b"\xff\xff") + bytes([IAC, EOR])


def read_script(path):
    """Return the terminal type and the steps of a host script."""
    terminal, steps = None, []
    for line in open(path, encoding="utf-8"):
        command, _, argument = line.rstrip("\n").partition(" ")
        if command == "type-5250":
            terminal = argument
        elif command == "record":
            steps.append(("host", record(argument).hex()))
        elif command == "negotiate":
            steps.append(("host", NEGOTIATION.hex()))
        elif command in ("type", "key"):
            steps.append((command, argument))
        elif command in ("host", "reply"):
            return None, []  # This script has its own negotiation.
    return terminal, steps


class Tn5250:
    """A running tn5250 that is connected to this script."""

    def __init__(self, program, terminal):
        """Start the program in a terminal with the size of the display."""
        server = socket.create_server(("127.0.0.1", 0))
        wide = terminal.startswith("3477")
        self.rows, self.columns = (27, 132) if wide else (24, 80)
        self.screen = pyte.Screen(self.columns, self.rows + 1)
        self.stream = pyte.ByteStream(self.screen)
        self.pid, self.terminal = pty.fork()
        if self.pid == 0:
            ioctl(0, TIOCSWINSZ, struct.pack("HHHH", self.rows + 1, self.columns, 0, 0))
            os.environ["TERM"] = "linux"  # pyte does not know all functions of xterm.
            os.execv(program, [program, f"env.TERM=IBM-{terminal}", "map=37", f"127.0.0.1:{server.getsockname()[1]}"])
        server.settimeout(10)
        self.host, _ = server.accept()

    def settle(self):
        """Read until the program is quiet. Return the data for the host."""
        out = b""
        quiet = time.monotonic() + 0.3
        while time.monotonic() < quiet:
            for source in select.select([self.terminal, self.host], [], [], 0.05)[0]:
                try:
                    data = os.read(self.terminal, 65536) if source == self.terminal else self.host.recv(65536)
                except OSError:
                    data = b""
                if not data:
                    raise EOFError("tn5250 stopped: " + " ".join("".join(self.screen.display).split())[-300:])
                if source == self.terminal:
                    self.stream.feed(data)
                else:
                    out += data
                quiet = time.monotonic() + 0.3
        return out

    def step(self, command, argument):
        """Do one step and return the cursor, the rows and the records."""
        if command == "host":
            self.host.sendall(bytes.fromhex(argument))
        else:
            os.write(self.terminal, (argument if command == "type" else KEYS[argument]).encode())
        out = self.settle()
        rows = [row.rstrip() for row in self.screen.display[:self.rows]]
        return (self.screen.cursor.y + 1, self.screen.cursor.x + 1), rows, out

    def close(self):
        """Stop the program."""
        self.host.close()
        os.kill(self.pid, 9)
        os.waitpid(self.pid, 0)


def run_replay(program, terminal, steps):
    """Do the steps in our program. Return the state after each step."""
    lines = "".join(f"{command} {argument}\n" for command, argument in steps)
    out = subprocess.run([program, "--display", "5250", "--model", "5" if terminal.startswith("3477") else "2",
                          "--input", "steps"], input=lines, capture_output=True, text=True, check=True).stdout
    states = []
    for part in re.split(r"^size ", out, flags=re.M)[1:]:
        lines = part.split("\n")
        cursor = tuple(int(number) for number in lines[1].split()[1:])
        states.append((cursor, [row.rstrip() for row in lines[3:-1]], bytes.fromhex(lines[2].removeprefix("output"))))
    return states


def compare(replay, program, path):
    """Compare the two programs for one script. Return the text to print."""
    terminal, steps = read_script(path)
    if terminal is None:
        return f"SKIP  {path}"
    ours = run_replay(replay, terminal, steps)
    other = Tn5250(program, terminal)
    lines = []
    try:
        for number, (step, state) in enumerate(zip(steps, ours), 1):
            try:
                cursor, rows, out = other.step(*step)
            except EOFError as error:
                lines.append(f"  step {number}: {step[0]} {step[1][:60]}\n    {error}")
                break
            found = []
            for row, pair in enumerate(zip(state[1], rows), 1):
                if pair[0] != pair[1]:
                    found += [f"    {row:3} ours   |{pair[0]}", f"        tn5250 |{pair[1]}"]
            if state[0] != cursor:
                found.append(f"    cursor: ours {state[0]}, tn5250 {cursor}")
            if without_opcode(state[2]) != without_opcode(out) and not (number == 1 and out.startswith(bytes([IAC]))):
                found += [f"    data: ours   {state[2].hex(' ')}", f"          tn5250 {out.hex(' ')}"]
            if found:
                lines += [f"  step {number}: {step[0]} {step[1][:60]}"] + found
    finally:
        other.close()
    return "\n".join([f"{'DIFF' if lines else 'SAME'}  {path}: {len(steps)} steps"] + lines)


def main():
    """Compare all scripts at the same time. The exit code is 1 for a difference."""
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda path: compare(sys.argv[1], sys.argv[2], path), sys.argv[3:]))
    print("\n".join(results))
    sys.exit(any(result.startswith("DIFF") for result in results))


if __name__ == "__main__":
    main()
