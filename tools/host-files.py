#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""A TN3270 host with the file transfer program IND$FILE.

    tools/host-files.py [--port PORT] [--screen] [--delay SECONDS] FOLDER

The host keeps its files in FOLDER. A text file has EBCDIC records, with the
control character NL after each one. With --screen, the host uses the method
with the screen, and without it the method with structured fields. Use this
program to examine file transfer without a real host.
"""
import argparse
import pathlib
import re
import socket
import time

from host5250 import EOR, IAC, NEGOTIATION, SEND_TYPE

TABLES = pathlib.Path(__file__).resolve().parent.parent / "core/src/ind_file_tables.cpp"
ENTER, PF2 = 0x7D, 0xF2
NEW_LINE = b"\x15"


def table(name):
    """Return 256 bytes from the source of the program."""
    body = re.search(name + r"\[256\] = \{(.*?)\};", TABLES.read_text(), re.DOTALL)[1]
    return bytes(int(text, 16) for text in re.findall(r"0x..", body))


TO_EBCDIC, TO_ASCII = table("kIndAsciiToEbcdic"), table("kIndEbcdicToAscii")


def characters():
    """Return the four tables of the screen method: {selector: bytes}."""
    body = TABLES.read_text().split("kCutTables[4]")[1]
    return {int(selector, 16): bytes(int(text, 16) for text in re.findall(r"0x..", data))
            for selector, data in re.findall(r"\{(0x..), \{(.*?)\}\}", body, re.DOTALL)}


CUT = characters()
SCREEN_CODES = CUT[0x5E]  # The bytes of the first table are also the characters.
DIGITS = "abcdefghijklmnopqrstuvwxyz&-.,:+ABCDEFGHIJKLMNOPQRSTUVWXYZ012345".encode("cp037")


def address(position):
    """Return the order Set Buffer Address with a 14-bit address."""
    return bytes([0x11]) + position.to_bytes(2, "big")


class Terminal:
    """The connection to a display."""

    def __init__(self, connection, delay):
        self.connection = connection
        self.delay = delay
        self.buffer = bytearray()

    def wait_for(self, pattern):
        """Wait for bytes from the terminal. Return the match and remove it."""
        while not (found := re.search(pattern, self.buffer, re.DOTALL)):
            data = self.connection.recv(65536)
            if not data:
                raise ConnectionError("The terminal ended the connection.")
            self.buffer += data
        found = [bytes(found[0]), *map(bytes, found.groups())]
        del self.buffer[: self.buffer.index(found[0]) + len(found[0])]
        return found

    def start(self):
        """Do the negotiation."""
        self.connection.sendall(NEGOTIATION + SEND_TYPE)
        print("Terminal:", self.wait_for(rb"\xff\xfa\x18\x00([^\xff]+)\xff\xf0")[1].decode(), flush=True)
        time.sleep(0.3)
        self.buffer.clear()

    def send(self, data):
        """Send a record."""
        time.sleep(self.delay)
        self.connection.sendall(data.replace(b"\xff", b"\xff\xff") + bytes([IAC, EOR]))

    def receive(self):
        """Return the next record."""
        end = bytes([IAC, EOR])
        start = 0
        while True:
            at = self.buffer.find(end, start)
            # FF FF EF is a data byte and not the end.
            count = 0
            while at > count and self.buffer[at - count - 1] == IAC:
                count += 1
            if at >= 0 and count % 2 == 0:
                record = bytes(self.buffer[:at]).replace(b"\xff\xff", b"\xff")
                del self.buffer[: at + 2]
                return record
            if at >= 0:
                start = at + 1
                continue
            data = self.connection.recv(65536)
            if not data:
                raise ConnectionError("The terminal ended the connection.")
            self.buffer += data

    def ask(self, data):
        """Send a record and return the answer."""
        self.send(data)
        return self.receive()


class FieldMethod:
    """File transfer with structured fields."""

    PART = 4096

    def __init__(self, terminal):
        self.terminal = terminal
        reply = terminal.ask(bytes.fromhex("f3 0005 01 ff 02"))
        at = reply.find(b"\x81\x95")
        self.limit = int.from_bytes(reply[at + 4:at + 6], "big") if at > 0 else self.PART
        print("The terminal accepts fields with", self.limit, "bytes.", flush=True)

    def request(self, *fields):
        """Send fields X'D0' and return the answer without its header."""
        data = b"".join((len(field) + 3).to_bytes(2, "big") + b"\xd0" + field for field in fields)
        return self.terminal.ask(b"\xf3" + data)[4:]

    def open(self, name):
        """Open the file or the message of the terminal."""
        header = bytes.fromhex("0012 010601010403 0a0a 00000000 1101010050055203f00309")
        return self.request(header + name) == bytes.fromhex("0009")

    def get(self):
        """Return the data of the terminal, or None after an error."""
        self.open(b"FT:DATA")
        out = bytearray()
        while True:
            reply = self.request(bytes.fromhex("4511 0105 0006 0009 0501 03 0000"), bytes.fromhex("4611 0104 0080"))
            if reply[:2] != b"\x46\x05":
                self.request(b"\x41\x12")
                return bytes(out) if reply[-2:] == b"\x22\x00" else None
            out += reply[13:]

    def insert(self, data):
        """Send data. Return False after an error."""
        part = self.limit - 32
        for at in range(0, len(data), part):
            content = data[at:at + part]
            reply = self.request(bytes.fromhex("4711 0105 0080 00"),
                                 b"\x47\x04\xc0\x80\x61" + (len(content) + 5).to_bytes(2, "big") + content)
            if reply[:2] != b"\x47\x05":
                self.request(b"\x41\x12")
                return False
        self.request(b"\x41\x12")
        return True

    def put(self, data):
        """Send a file."""
        self.open(b"FT:DATA")
        return self.insert(data)

    def end(self, good, message):
        """Send the last message."""
        self.open(b"FT:MSG ")
        self.insert(message.encode("ascii") + b"$")


class ScreenMethod:
    """File transfer with data on the screen."""

    PART = 1900

    def __init__(self, terminal):
        self.terminal = terminal
        self.number = 0
        self.selected = None
        self.control(0x8181)

    def frame(self, start, content=b"", answer=True):
        """Send a screen and return the answer."""
        data = b"\xf5\xc3" + address(0) + start + content
        if answer:
            data += address(1914) + b"\x1d\xc1"
        return self.terminal.ask(data + address(1919) + b"\x1d\xf0")

    def control(self, status, message=""):
        """Send a screen with a status."""
        return self.frame(b"\xc3\x81" + status.to_bytes(2, "big"), message.encode("cp037"))

    def digit(self):
        """Return the number of the next screen."""
        self.number += 1
        return DIGITS[self.number % 64:self.number % 64 + 1]

    def get(self):
        """Return the data of the terminal, or None after an error."""
        out = bytearray()
        while True:
            reply = self.frame(b"\xc2\x1d\xc1\xc1" + self.digit(), answer=False)
            if reply[0] != ENTER:
                return None
            field = reply[6:]
            data = field[5:5 + DIGITS.index(field[3]) * 64 + DIGITS.index(field[4])]
            if data == b"\x5c\xa9":
                return bytes(out)
            for code in data:
                if code in CUT:
                    self.selected = CUT[code]
                else:
                    out.append(self.selected[SCREEN_CODES.index(code)])

    def put(self, data):
        """Send a file."""
        places = {}
        for selector, content in CUT.items():
            for place, byte in enumerate(content):
                if byte or (selector == 0x5C and place == 1):
                    places.setdefault(byte, (selector, SCREEN_CODES[place]))
        codes, selected = bytearray(), None
        for byte in data + b"\x00":  # The last byte only ends the loop.
            if len(codes) >= self.PART:
                if not self.data(bytes(codes)):
                    return False
                codes.clear()
            selector, code = places[byte]
            if selector != selected:
                codes.append(selector)
                selected = selector
            codes.append(code)
        # Remove the last byte, and its selector if it has one.
        del codes[-1:]
        if codes and codes[-1] in CUT:
            del codes[-1:]
        return (not codes or self.data(bytes(codes))) and self.data(b"\x5c\xa9")

    def data(self, codes):
        """Send one screen with data. Return False if the terminal stops."""
        length = bytes([DIGITS[len(codes) // 64], DIGITS[len(codes) % 64]])
        return self.frame(b"\xc1" + self.digit() + DIGITS[:1] + length, codes)[0] == ENTER

    def end(self, good, message):
        """Send the last status."""
        self.control(0x8189 if good else 0x8194, message)


class Host:
    """The command line of the host."""

    def __init__(self, terminal, folder, method):
        self.terminal, self.folder, self.method = terminal, folder, method

    def run(self):
        """Do commands until the connection ends."""
        lines = ["OPENPCOMM TEST HOST", "", "READY"]
        while True:
            text = b"".join(address(80 * row + 1) + line[:78].encode("cp037") for row, line in enumerate(lines[-22:]))
            place = 80 * len(lines[-22:])
            self.terminal.send(b"\xf5\xc3" + text + address(place) + b"\x1d\x40\x13" + address(1919) + b"\x1d\x40")
            record = self.terminal.receive()
            command = re.sub(rb"\x11..", b"", record[3:]).decode("cp037").replace("\0", "").strip()
            if record[0] != ENTER or not command:
                lines = ["READY"]
                continue
            print("Command:", command, flush=True)
            lines += [command, *self.do(command), "READY"]

    def do(self, command):
        """Do a command and return its text."""
        words = command.replace("(", " ( ", 1).split() if " (" in command else command.split()
        if words[0].upper() == "LIST":
            return [f"{path.name:44} {path.stat().st_size:>10}" for path in sorted(self.folder.iterdir())] or ["NO FILES"]
        found = re.match(r"IND\$FILE (PUT|GET) (.*?)(?: \(?((?:ASCII|BINARY|APPEND|RECFM|NOCRLF|CRLF).*))?$", command, re.I)
        if not found:
            return [f"COMMAND {words[0].upper()} NOT FOUND"]
        start = time.monotonic()
        size = self.transfer(found[1].upper() == "PUT", found[2].strip().upper(), (found[3] or "").upper().split())
        seconds = time.monotonic() - start
        return [f"{size} BYTES IN {seconds:.2f} SECONDS"]

    def transfer(self, put, name, options):
        """Transfer a file. Return the number of bytes on the line."""
        path = self.folder / name.replace("'", "").replace("/", "_")
        method = self.method(self.terminal)
        text, lines = "ASCII" in options, "CRLF" in options
        if not put and not path.exists():
            method.end(False, "TRANS17 MISSING OR INCORRECT DATA SET NAME")
            return 0
        if put:
            data = method.get()
            if data is not None:
                content = data.replace(b"\r\n", b"\n").translate(TO_EBCDIC).replace(TO_EBCDIC[10:11], NEW_LINE) if lines \
                    else data.translate(TO_EBCDIC) if text else data
                old = path.read_bytes() if "APPEND" in options and path.exists() else b""
                path.write_bytes(old + content)
        else:
            data = path.read_bytes()
            if lines:
                data = b"\r\n".join(line.translate(TO_ASCII) for line in data.split(NEW_LINE))
            elif text:
                data = data.translate(TO_ASCII)
            data = data + b"\x1a" if text else data
            data = data if method.put(data) else None
        good = data is not None
        method.end(good, "TRANS03 FILE TRANSFER COMPLETE" if good else "TRANS14 THE TERMINAL STOPPED THE TRANSFER")
        return len(data or b"")


def main():
    """Read the arguments and serve one display after the other."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--port", type=int, default=3289)
    parser.add_argument("--screen", action="store_true", help="use the method with the screen")
    parser.add_argument("--delay", type=float, default=0, help="the time before each record")
    parser.add_argument("folder", type=pathlib.Path)
    options = parser.parse_args()
    options.folder.mkdir(exist_ok=True)
    with socket.create_server(("", options.port)) as server:
        print("The host waits on port", options.port, flush=True)
        while True:
            connection, _ = server.accept()
            with connection:
                try:
                    connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                    terminal = Terminal(connection, options.delay)
                    terminal.start()
                    Host(terminal, options.folder, ScreenMethod if options.screen else FieldMethod).run()
                except (ConnectionError, OSError) as error:
                    print(error, flush=True)


if __name__ == "__main__":
    main()
