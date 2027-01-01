#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Test the DOS program in FreeDOS, with a network card and two hosts.

    tools/dos-smoke.py OPENPCOM.EXE [--files DIR] [--picture FILE.png] [--memory MB]

The computer starts one 3270 session and one 5250 session. The test plays
the 3270 script with the real keyboard, changes to the 5250 session, uses the
mouse, and ends the program. It needs qemu-system-i386 and mtools, and
downloads FreeDOS and the drivers the first time.
"""
import argparse
import pathlib
import socket
import tempfile
import threading
import time

import dos_machine
from host5250 import parse, read_commands, serve

SCRIPTS = pathlib.Path(__file__).resolve().parent.parent / "core/tests/data/hosts"
# The PC keys for the key names of the scripts.
KEYS = {"Enter": "ret", "SysReq": "shift-esc", "Reset": "ctrl", "Tab": "tab"}
GATEWAY = "10.0.2.2"  # QEMU gives this address to the computer that runs it.
TIMEOUT = 60


def compare(name, actual, expected):
    """Stop the test if two values are different."""
    if actual != expected:
        raise AssertionError(f"{name}\n  actual:   {actual!r}\n  expected: {expected!r}")


def play(machine, connection, path):
    """Play a 3270 host script.

    machine:    The computer, which gets the keys.
    connection: The connection from the program.
    path:       The script.
    """
    connection.settimeout(TIMEOUT)
    for command, data in read_commands(path):
        if command == "host":
            connection.sendall(parse(data))
        elif command == "reply":
            expected = parse(data)
            actual = b""
            while len(actual) < len(expected):
                part = connection.recv(len(expected) - len(actual))
                if not part:
                    break
                actual += part
            compare(f"{path.name}: reply {data}", actual, expected)
        elif command == "screen":
            row, column, text = data.split(" ", 2)
            # Code page 437 has a different character for the dot.
            machine.wait_for(text.replace("\u25cf", "\x07"), TIMEOUT)
            actual = machine.text()[int(row) - 1][int(column) - 1:]
            compare(f"{path.name}: screen {data}", actual[:len(text)], text.replace("\u25cf", "\x07"))
        elif command == "type":
            machine.type(data)
        elif command == "key":
            machine.press(KEYS[data])


def serve_5250(server):
    """Show the records of a 5250 script to one terminal."""
    records = [data for command, data in read_commands(SCRIPTS / "tn5250-list.txt") if command == "record"]
    connection, _ = server.accept()
    with connection:
        try:
            serve(connection, records)
        except (EOFError, OSError):
            pass  # The program ended the connection.


def profile(display, port):
    """Return the lines of a profile for a local host."""
    return ["[Communication]", f"Link=telnet{display}", f"Session={display}",
            f"[Telnet{display}]", f"HostName={GATEWAY}", f"HostPortNumber={port}"]


def test(machine, server, picture):
    """Use the program as a user does."""
    server.settimeout(TIMEOUT)
    start = time.monotonic()
    connection, _ = server.accept()
    print(f"connected after {time.monotonic() - start:.1f} s", flush=True)
    machine.wait_for("Work with Members", TIMEOUT)
    machine.press("ctrl-tab")
    with connection:
        play(machine, connection, SCRIPTS / "tn3270.txt")
        print("the 3270 script is correct", flush=True)
        machine.press("ctrl-tab")
        machine.wait_for("More...")
        if picture:
            machine.picture(picture.resolve())
        machine.click(19, 9)
        machine.wait_for("20/010")
        # A click on the last row opens the menu bar.
        machine.click(24, 4)
        machine.wait_for("Exit to DOS")
        print("the 5250 session and the mouse are correct", flush=True)
        machine.press("x")
        machine.wait_for("The exit ends the connections")
        machine.press("ret")
        machine.wait_for("END OF BATCH")


def main():
    """Read the options, prepare the computer and do the test."""
    options = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    options.add_argument("program", type=pathlib.Path)
    options.add_argument("--files", type=pathlib.Path, default=pathlib.Path.home() / ".cache/openpcomm-dos",
                         help="the directory that keeps FreeDOS and the drivers")
    options.add_argument("--picture", type=pathlib.Path, help="save a picture of the 5250 session")
    options.add_argument("--memory", type=int, default=4, help="the memory of the computer in MB")
    arguments = options.parse_args()
    dos_machine.fetch(arguments.files)
    with (tempfile.TemporaryDirectory() as work, socket.create_server(("127.0.0.1", 0)) as host3270,
          socket.create_server(("127.0.0.1", 0)) as host5250):
        machine = dos_machine.DosMachine(
            arguments.files, work, ["OPENPCOM A.WS B.WS", "ECHO END OF BATCH"],
            {"OPENPCOM.EXE": arguments.program}, memory=arguments.memory)
        for name, display, server in (("A.WS", 3270, host3270), ("B.WS", 5250, host5250)):
            machine.write(name, profile(display, server.getsockname()[1]))
        threading.Thread(target=serve_5250, args=(host5250,), daemon=True).start()
        with machine:
            try:
                test(machine, host3270, arguments.picture)
            except Exception:
                print("the screen:", *machine.text(), sep="\n", flush=True)
                raise
    print("passed")


if __name__ == "__main__":
    main()
