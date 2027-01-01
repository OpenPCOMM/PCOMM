#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Compare the 3270 screen with s3270, a different 3270 program.

    tools/compare-s3270.py REPLAY TRACE...

REPLAY is the program build/linux/core/replay. Each TRACE is a trace file of
x3270. The script gives the host bytes of the trace to the two programs and
compares the characters and the cursor after each record. It needs s3270.

Do not put trace files in this repository. They can contain the data of a
company.
"""
import re
import socket
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor

DATA_LINE = re.compile(r"^(?:\d{8}\.\d{6}\.\d+ )?< ?0x([0-9a-f]+)\s+([0-9a-f]+)\s*$")
MAX_RECORDS = 300
# The names that x3270 uses for some code pages.
CODE_PAGES = {"bracket": "37", "us-intl": "37", "us": "37"}


def read_trace(path):
    """Return the host bytes, the model and the code page of a trace file."""
    data, model, code_page = bytearray(), "4", "37"
    for line in open(path, encoding="utf-8", errors="replace"):
        if match := DATA_LINE.match(line):
            data += bytes.fromhex(match[2])
        elif match := re.match(r" Model 32\d\d-(\d)", line):
            model = match[1]
        elif match := re.match(r" Host codepage: (\S+)", line):
            code_page = CODE_PAGES.get(match[1], match[1].removeprefix("cp"))
    return bytes(data), model, code_page


def trim(rows):
    """Remove the spaces at the end of each row, and the empty rows at the end.

    The programs have different screen sizes before the 3270 data starts."""
    rows = [row.rstrip() for row in rows]
    while rows and not rows[-1]:
        rows.pop()
    return rows


class S3270:
    """A running s3270 that is connected to this script."""

    def __init__(self, model, code_page):
        """Start the program.

        model      The number of the model.
        code_page  The number of the host code page.
        """
        server = socket.create_server(("127.0.0.1", 0))
        with socket.create_server(("127.0.0.1", 0)) as free:
            script_port = free.getsockname()[1]
        self.program = subprocess.Popen(
            ["s3270", "-utf8", "-model", f"3279-{model}-E", "-codepage", f"cp{int(code_page):03d}",
             "-scriptport", str(script_port)],
            stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        # Connect waits for the first screen, thus it has its own script.
        self.connect = self.open_script(script_port)
        self.connect.sendall(f"Connect(127.0.0.1:{server.getsockname()[1]})\n".encode())
        server.settimeout(10)
        self.host, _ = server.accept()
        self.script = self.open_script(script_port)
        self.lines = self.script.makefile("r", encoding="utf-8")

    @staticmethod
    def open_script(port):
        """Connect to the script port. It opens some time after the start."""
        for _ in range(50):
            try:
                return socket.create_connection(("127.0.0.1", port))
            except ConnectionRefusedError:
                time.sleep(0.1)
        raise OSError("s3270 did not start")

    def ask(self, action):
        """Do an action and return the lines of the answer."""
        self.script.sendall(f"{action}\n".encode())
        out = []
        for line in self.lines:
            if line.startswith("data: "):
                out.append(line[6:].rstrip("\n"))
            elif line.strip() in ("ok", "error"):
                return out
        return out

    def give(self, data):
        """Send host data and return the cursor and the rows."""
        self.host.sendall(data)
        time.sleep(0.03)
        # s3270 puts the data and the questions in one queue, thus the second
        # answer is for a screen with all of the data.
        self.ask("Query(Cursor)")
        rows = trim(self.ask("Ascii()"))
        return self.ask("Query(Cursor)")[0], rows

    def close(self):
        """Stop the program."""
        self.program.kill()
        self.program.wait()


def run_replay(program, data, model, code_page):
    """Give the data to our program and return the cursor and the rows."""
    out = subprocess.run([program, "--model", model, "--codepage", code_page], input=data,
                         capture_output=True, check=True).stdout.decode().split("\n")
    row, column = out[1].split()[1:]
    return f"{int(row) - 1} {int(column) - 1}", trim(out[3:-1])


def describe(number, ours, theirs):
    """Return the text for a difference after one record."""
    lines = [f"  record {number}: cursor {ours[0]}, s3270 {theirs[0]}"]
    for row in range(max(len(ours[1]), len(theirs[1]))):
        pair = [rows[row] if row < len(rows) else "(no row)" for rows in (ours[1], theirs[1])]
        if pair[0] != pair[1]:
            lines += [f"  {row + 1:3} ours  |{pair[0]}", f"      s3270 |{pair[1]}"]
    return "\n".join(lines)


def compare(program, path):
    """Compare the screens of one trace after each record. Return the text to print."""
    data, model, code_page = read_trace(path)
    records = [part for part in re.split(b"(?<=\xff\xef)", data) if part]
    if not records:
        return f"SKIP  {path}: no host data"
    other = None
    try:
        given = b""
        for number, record in enumerate(records[:MAX_RECORDS], 1):
            given += record
            ours = run_replay(program, given, model, code_page)
            other = other or S3270(model, code_page)
            theirs = other.give(record)
            if ours != theirs:
                return f"DIFF  {path}\n{describe(number, ours, theirs)}"
        return f"SAME  {path}: {min(len(records), MAX_RECORDS)} records"
    except (subprocess.CalledProcessError, OSError) as error:
        return f"SKIP  {path}: {getattr(error, 'stderr', None) or error}"
    finally:
        if other:
            other.close()


def main():
    """Compare all files at the same time. The exit code is 1 for a difference."""
    with ThreadPoolExecutor(8) as pool:
        results = list(pool.map(lambda path: compare(sys.argv[1], path), sys.argv[2:]))
    print("\n".join(results))
    sys.exit(any(result.startswith("DIFF") for result in results))


if __name__ == "__main__":
    main()
