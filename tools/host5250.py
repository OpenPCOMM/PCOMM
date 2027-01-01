#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""A 5250 host that shows the screens of a host script.

    tools/host5250.py [--port PORT] SCRIPT...

Each SCRIPT is a file from core/tests/data/hosts. The host accepts one
connection at a time. It sends the next record of the script after each
record from the terminal. After the last record it starts again. Use it to
examine the program without an IBM i system.
"""
import argparse
import re
import socket
import struct

IAC, EOR = 255, 239
# The start of a connection: DO Terminal Type, End of Record and Binary, and
# WILL End of Record and Binary. Then the request for the terminal type.
NEGOTIATION = bytes([IAC, 253, 24, IAC, 253, 25, IAC, 251, 25, IAC, 253, 0, IAC, 251, 0])
SEND_TYPE = bytes([IAC, 250, 24, 1, IAC, 240])


# The names that a script can use for a byte.
NAMES = {"IAC": 255, "DONT": 254, "DO": 253, "WONT": 252, "WILL": 251, "SB": 250, "SE": 240, "EOR": 239,
         "BINARY": 0, "TERMINAL-TYPE": 24, "END-OF-RECORD": 25, "NEW-ENVIRON": 39, "TN3270E": 40}


def parse(text):
    """Return the bytes for the notation of the host scripts."""
    out = bytearray()
    for part in re.findall(r'"[^"]*"|\'[^\']*\'|\S+', text):
        if part[0] in "\"'":
            out += part[1:-1].encode("cp037" if part[0] == '"' else "ascii")
        else:
            out += bytes([NAMES[part]]) if part in NAMES else bytes.fromhex(part)
    return bytes(out)


def record(text):
    """Return a record with its header and with the bytes that Telnet adds."""
    operation, data = parse(text)[:1], parse(text)[1:]
    body = struct.pack(">HHHBH", len(data) + 10, 0x12A0, 0, 4, 0) + operation + data
    return body.replace(b"\xff", b"\xff\xff") + bytes([IAC, EOR])


def read_commands(path):
    """Return the lines of a host script as pairs: the command and its data."""
    with open(path, encoding="utf-8") as script:
        return [tuple(line.rstrip("\n").partition(" ")[::2]) for line in script if line.strip() and line[0] != "#"]


def read_record(connection, buffer):
    """Wait for the next record from the terminal. Return its data."""
    while True:
        end = re.search(rb"(?<!\xff)((?:\xff\xff)*)\xff\xef", buffer)
        if end:
            found = bytes(buffer[:end.end(1)])
            del buffer[:end.end()]
            start = found.find(b"\x12\xa0")
            return found[start + 8:].replace(b"\xff\xff", b"\xff")
        data = connection.recv(65536)
        if not data:
            raise EOFError
        buffer += data


def serve(connection, records):
    """Show the records until the terminal stops the connection."""
    buffer = bytearray()
    connection.sendall(NEGOTIATION + SEND_TYPE)
    while True:
        for text in records:
            connection.sendall(record(text))
            # A terminal sends the error data of a record as an answer also.
            print("terminal:", read_record(connection, buffer).hex(" "), flush=True)


def main():
    """Read the options and accept connections."""
    options = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    options.add_argument("--port", type=int, default=2324)
    options.add_argument("script", nargs="+")
    arguments = options.parse_args()
    records = [data for path in arguments.script for command, data in read_commands(path) if command == "record"]
    with socket.create_server(("127.0.0.1", arguments.port)) as server:
        while True:
            connection, _ = server.accept()
            with connection:
                try:
                    serve(connection, records)
                except (EOFError, OSError) as error:
                    print("end of connection", error, flush=True)


if __name__ == "__main__":
    main()
