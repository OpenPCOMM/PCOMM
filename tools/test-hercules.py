#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Test 3270 and VT sessions with Hercules, an emulator of IBM mainframes.

    tools/test-hercules.py REPLAY HERCULES [--modules DIRECTORY] [--only TEXT]

REPLAY is the program build/linux/core/replay. HERCULES is the program
hercules. Each test starts Hercules without an operating system. Then it puts
a small channel program into the storage, starts it, and examines the screen
of our program and the storage of Hercules.
"""
import argparse
import os
import re
import select
import socket
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

DISPLAY, CONSOLE = 0x0C0, 0x009
CHANNEL_PROGRAM, PROGRAM, WAIT_STATE = 0x700, 0x200, 0x300
OUTPUT, INPUT, INPUT_SIZE = 0x1000, 0x3000, 0x2000
# The channel commands for a local 3270, and the commands of a 3215.
WRITE, ERASE_WRITE, ERASE_WRITE_ALTERNATE, STRUCTURED = 0x01, 0x05, 0x0D, 0x11
READ_BUFFER, READ_MODIFIED, ERASE_UNPROTECTED = 0x02, 0x06, 0x0F
WRITE_LINE, READ_LINE, NO_OPERATION = 0x09, 0x0A, 0x03
CHAIN, NO_LENGTH_CHECK = 0x40, 0x20
TIMEOUT = 10
# The message of Hercules for a connection that stopped.
CLOSED = "HHC01022I"


def free_port():
    """Return a TCP port that no program uses."""
    with socket.create_server(("127.0.0.1", 0)) as server:
        return server.getsockname()[1]


def ebcdic(text):
    """Return text in the host code page 037."""
    return text.encode("cp037")


def address(position):
    """Return Set Buffer Address for a position, with a 12-bit address."""
    codes = (b"\x40\xc1\xc2\xc3\xc4\xc5\xc6\xc7\xc8\xc9JKLMNO\x50\xd1\xd2\xd3\xd4\xd5\xd6\xd7\xd8\xd9Z[\\]^_"
             b"\x60a\xe2\xe3\xe4\xe5\xe6\xe7\xe8\xe9jklmno\xf0\xf1\xf2\xf3\xf4\xf5\xf6\xf7\xf8\xf9z{|}~\x7f")
    return bytes([0x11, codes[position >> 6], codes[position & 63]])


class Hercules:
    """A running Hercules with one 3270 device and one 3215 console."""

    def __init__(self, program, modules, directory):
        """Start the program.

        program    The path of hercules.
        modules    The directory of the device modules, or None.
        directory  An empty directory for the files.
        """
        self.port, self.reads = free_port(), 0
        path = os.path.join(directory, "hercules.cnf")
        with open(path, "w", encoding="ascii") as file:
            file.write(f"ARCHLVL S/370\nMAINSIZE 2\nNUMCPU 1\nCNSLPORT 127.0.0.1:{self.port}\n"
                       f"{CONSOLE:04X} 3215 noprompt\n{DISPLAY:04X} 3270\n")
        command = [program, "-f", path, "-r", os.devnull] + (["-p", modules] if modules else [])
        self.log = open(os.path.join(directory, "hercules.log"), "w+", encoding="utf-8", errors="replace")
        self.program = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=self.log,
                                        stderr=subprocess.STDOUT, text=True, cwd=directory)
        self.wait_for(f"connections on port {self.port}")
        # The restart PSW starts the program. The wait PSW stops the processor.
        self.store(0, f"0000000000{PROGRAM:06X}")
        self.store(WAIT_STATE, "0002000000000000")

    def text(self):
        """Return all messages."""
        self.log.flush()
        with open(self.log.name, encoding="utf-8", errors="replace") as file:
            return file.read()

    def messages(self):
        """Return the last messages, without the commands of this script."""
        lines = [line for line in self.text().split("\n") if not re.search("HHC(01603|02290)I", line)]
        return "\n".join(lines[-10:])

    def wait_for(self, words):
        """Wait for a message, and return all messages.

        words  A part of the message.
        """
        end = time.monotonic() + TIMEOUT
        while time.monotonic() < end and self.program.poll() is None:
            text = self.text()
            if words in text:
                return text
            time.sleep(0.02)
        raise TimeoutError(f"Hercules did not write '{words}':\n{self.messages()}")

    def command(self, text):
        """Give a command to Hercules."""
        self.program.stdin.write(text + "\n")
        self.program.stdin.flush()

    def store(self, at, digits):
        """Write hexadecimal digits into the storage."""
        for i in range(0, len(digits), 32):
            self.command(f"r {at + i // 2:X}={digits[i:i + 32]}")

    def read(self, at, size):
        """Return bytes from the storage."""
        self.reads += 1
        first, last = f"* read {self.reads} starts", f"* read {self.reads} ends"
        for command in (first, f"r {at:X}.{size:X}", last):
            self.command(command)
        text = self.wait_for(last).split(first)[1]
        out = bytearray()
        for line in re.findall(r"R:[0-9A-F]{8}  ((?:[0-9A-F]{2,8} ?)+)", text):
            out += bytes.fromhex(line)
        return bytes(out[:size])

    def start(self, device, commands):
        """Start a channel program.

        device    The device number.
        commands  A list of pairs: the command code, and the data for a
                  write command or the size for a read command.
        """
        at, words = OUTPUT, ""
        reads = 0
        for number, (code, data) in enumerate(commands):
            flags = NO_LENGTH_CHECK | (CHAIN if number + 1 < len(commands) else 0)
            if isinstance(data, int):
                place, size = INPUT + reads * INPUT_SIZE, data
                reads += 1
            else:
                place, size = at, max(len(data), 1)
                self.store(at, data.hex() or "00")
                at += size + 16 & ~15
            words += f"{code:02X}{place:06X}{flags:02X}00{size:04X}"
        self.store(CHANNEL_PROGRAM, words)
        # Wait until the device is free, start the program, wait for its end.
        test = f"9D000{device:03X}"
        self.store(PROGRAM, f"{test}4770{PROGRAM:04X}4110{CHANNEL_PROGRAM:04X}50100048"
                            f"9C000{device:03X}{test}4720{PROGRAM + 20:04X}8200{WAIT_STATE:04X}")
        self.store(0x40, "0" * 16)
        self.command("restart")

    def finish(self):
        """Wait for the end of the channel program. Return the status and the residual count."""
        end = time.monotonic() + TIMEOUT
        while time.monotonic() < end:
            word = self.read(0x40, 8)
            if word[4] & 0x06:  # Device End or Unit Check
                return word[4], word[6] << 8 | word[7]
            time.sleep(0.02)
        raise TimeoutError(f"the channel program did not stop: {word.hex(' ')}\n{self.messages()}")

    def close(self):
        """Stop the program."""
        self.program.kill()
        self.program.wait()
        self.log.close()


class Client:
    """Our session, connected to Hercules."""

    def __init__(self, program, port, *arguments):
        """Connect a session. The arguments go to the program."""
        self.program = subprocess.Popen([program, "--input", "steps", *arguments], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.link = socket.create_connection(("127.0.0.1", port), TIMEOUT)
        self.rows, self.cursor, self.sent, self.closed = [], (0, 0), b"", False

    def step(self, line):
        """Do one step, send the answer, and keep the state."""
        self.program.stdin.write(line + "\n")
        self.program.stdin.flush()
        out = self.program.stdout
        rows = int(out.readline().split()[1])
        self.cursor = tuple(int(number) for number in out.readline().split()[1:])
        answer = bytes.fromhex("".join(out.readline().split()[1:]))
        self.rows = [out.readline().rstrip("\n") for _ in range(rows)]
        self.sent += answer
        if answer:
            self.link.sendall(answer)

    def receive(self, seconds=0.3):
        """Use the data of the host until the host is silent for a time."""
        while not self.closed and select.select([self.link], [], [], seconds)[0]:
            try:
                data = self.link.recv(65536)
            except ConnectionResetError:
                data = b""
            if data:
                self.step("host " + data.hex())
            self.closed = not data

    def wait_for(self, text):
        """Use the data of the host until the screen has a text."""
        end = time.monotonic() + TIMEOUT
        while time.monotonic() < end:
            self.receive(0.05)
            if text in "\n".join(self.rows):
                return
        raise TimeoutError(f"the screen does not show '{text}':\n" + "\n".join(self.rows))

    def close(self):
        """Stop the connection."""
        self.link.close()
        self.program.kill()
        self.program.wait()


class Suite:
    """All tests. A method with a name that starts with test_ is one test."""

    def __init__(self, replay, hercules):
        """Keep the program and the host."""
        self.replay, self.host, self.clients = replay, hercules, []

    def open(self, device, *arguments):
        """Start a session and keep it for the end of the test."""
        client = Client(self.replay, self.host.port, *arguments)
        self.clients.append((device, client))
        return client

    def connect(self, *arguments):
        """Connect a 3270 session to the first device and wait for its first screen."""
        client = self.open(DISPLAY, "--lu", f"{DISPLAY:04X}", *arguments)
        client.wait_for(f"{DISPLAY:04X}")
        check("unavailable" in "\n".join(client.rows), False)
        return client

    def close(self):
        """Stop the sessions, and wait until Hercules knows that they stopped.

        Hercules does not read from a device that has an interrupt, thus a
        channel program without a function removes the interrupt first."""
        for device, client in self.clients:
            self.run(client, [(NO_OPERATION, b"")], device)
            count = self.host.text().count(CLOSED)
            client.close()
            end = time.monotonic() + TIMEOUT
            while self.host.text().count(CLOSED) == count and time.monotonic() < end:
                time.sleep(0.02)
        self.clients = []

    def run(self, client, commands, device=DISPLAY):
        """Do a channel program while the client answers. Return the status."""
        self.host.start(device, commands)
        client.receive()
        return self.host.finish()

    def test_first_screen(self):
        """Each model gets the first screen after the options."""
        for model in "2345":
            client = self.connect("--model", model)
            check(len(client.rows), 24)
            self.close()

    def test_refused_device(self):
        """A device that does not exist gives a screen with the cause."""
        client = self.open(DISPLAY, "--lu", "0ABC")
        client.wait_for("0ABC unavailable")

    def test_write_and_enter(self):
        """A screen with a field, and the data of the Enter key."""
        client = self.connect()
        screen = b"\xc3" + address(80) + b"\x1d\x60" + ebcdic("NAME") + b"\x1d\x40\x13"
        status, _ = self.run(client, [(ERASE_WRITE, screen)])
        check(status, 0x0C)
        check(client.rows[1][:6], " NAME ")
        client.step("type sydney")
        client.step("key Enter")
        status, rest = self.run(client, [(READ_MODIFIED, 256)])
        expected = b"\x7d" + address(92)[1:] + address(86) + ebcdic("sydney")
        check(status, 0x0C)
        check(self.host.read(INPUT, 256 - rest), expected)
        # Without a key, Hercules asks the terminal for the data.
        status, rest = self.run(client, [(WRITE, b"\xc2"), (READ_MODIFIED, 256)])
        check(self.host.read(INPUT, 256 - rest), b"\x60" + expected[1:])
        status, _ = self.run(client, [(ERASE_UNPROTECTED, b"")])
        check(client.rows[1].rstrip(), " NAME")

    def test_short_read(self):
        """PA and Clear send only the AID."""
        client = self.connect()
        self.run(client, [(ERASE_WRITE, b"\xc3\x1d\x40\x13")])
        for key, aid in (("Pa1", 0x6C), ("Clear", 0x6D)):
            client.step("key " + key)
            _, rest = self.run(client, [(READ_MODIFIED, 256)])
            check(self.host.read(INPUT, 256 - rest), bytes([aid]))
            self.run(client, [(WRITE, b"\xc2")])

    def test_chained_writes(self):
        """A write in the same channel program continues after the last one."""
        client = self.connect()
        self.run(client, [(ERASE_WRITE, b"\xc2" + address(160) + ebcdic("ONE")), (WRITE, b"\xc2" + ebcdic("TWO"))])
        check(client.rows[2].rstrip(), "ONETWO")

    def test_read_buffer(self):
        """Read Buffer gives all positions, also from the position of a write."""
        client = self.connect()
        screen = b"\xc2\x1d\x60" + ebcdic("TITLE") + b"\x29\x02\xc0\x40\x42\xf2" + ebcdic("INPUT") + b"\x13"
        self.run(client, [(ERASE_WRITE, screen)])
        _, rest = self.run(client, [(READ_BUFFER, INPUT_SIZE)])
        size = INPUT_SIZE - rest
        check(size, 3 + 1920 + 2)
        check(self.host.read(INPUT, 17), b"\x60" + address(12)[1:] + b"\x1d\x60" + ebcdic("TITLE") + b"\x1d\x40"
              + ebcdic("INPUT"))
        # Hercules removes the positions before the end of the write.
        _, rest = self.run(client, [(WRITE, b"\xc2" + address(6)), (READ_BUFFER, INPUT_SIZE)])
        check(INPUT_SIZE - rest, size - 7)
        check(self.host.read(INPUT, 10)[3:], b"\x1d\x40" + ebcdic("INPUT"))

    def test_sysreq(self):
        """SysReq goes as Test Request. Read Buffer then has the usual format."""
        client = self.connect()
        self.run(client, [(ERASE_WRITE, b"\xc3\x1d\x40" + ebcdic("A") + b"\x13")])
        client.step("key SysReq")
        _, rest = self.run(client, [(READ_MODIFIED, 256)])
        check(self.host.read(INPUT, 256 - rest), b"\x01\x6c\x61\x02")
        _, rest = self.run(client, [(READ_BUFFER, INPUT_SIZE)])
        check(INPUT_SIZE - rest, 3 + 1920 + 1)
        check(self.host.read(INPUT, 6), b"\xf0" + address(2)[1:] + b"\x1d\x40" + ebcdic("A"))

    def test_query(self):
        """The query replies go through the structured field command."""
        client = self.connect("--model", "4")
        self.run(client, [(STRUCTURED, bytes.fromhex("000501ff02"))])
        _, rest = self.run(client, [(READ_MODIFIED, INPUT_SIZE)])
        reply = self.host.read(INPUT, INPUT_SIZE - rest)
        check(reply[0], 0x88)
        fields, at = [], 1
        while at < len(reply):
            fields.append(reply[at + 3])
            at += reply[at] << 8 | reply[at + 1]
        check(at, len(reply))
        check(fields[:2], [0x80, 0x81])
        # The alternate size of a model 4 has 43 rows.
        self.run(client, [(ERASE_WRITE_ALTERNATE, b"\xc3" + address(42 * 80) + ebcdic("END") + b"\x13")])
        check(len(client.rows), 43)
        check(client.rows[42].rstrip(), "END")

    def test_data_with_ff(self):
        """The byte X'FF' goes through Telnet in the two directions."""
        client = self.connect()
        self.run(client, [(ERASE_WRITE, b"\xc2\x1d\x40\xff\xff" + ebcdic("A") + b"\x13")])
        check(client.rows[0][1:4], "\u25cf\u25cfA")
        self.run(client, [(READ_BUFFER, INPUT_SIZE)])
        check(self.host.read(INPUT, 8)[3:], b"\x1d\x40\xff\xff" + ebcdic("A"))

    def test_line_console(self):
        """A 3215 console gets a line that the user edited."""
        client = self.open(CONSOLE, "--display", "vt")
        client.wait_for("connected")
        self.run(client, [(WRITE_LINE, ebcdic("READY"))], CONSOLE)
        client.wait_for("READY")
        client.step("type logom")
        client.step("key Backspace")
        client.step("type n")
        client.receive(0.1)
        client.step("key Enter")
        _, rest = self.run(client, [(READ_LINE, 80)], CONSOLE)
        check(self.host.read(INPUT, 80 - rest), ebcdic("logon"))
        check("logon" in "\n".join(client.rows), True)


def check(actual, expected):
    """Stop the test if two values are different."""
    if actual != expected:
        show = [value.hex(" ") if isinstance(value, bytes) else repr(value) for value in (actual, expected)]
        raise AssertionError(f"\n    actual:   {show[0]}\n    expected: {show[1]}")


def run_test(name, arguments):
    """Do one test with its own Hercules. Return the text to print."""
    with tempfile.TemporaryDirectory() as directory:
        host = suite = None
        try:
            host = Hercules(arguments.hercules, arguments.modules, directory)
            suite = Suite(arguments.replay, host)
            getattr(suite, name)()
            return f"PASS  {name}"
        except (AssertionError, TimeoutError, OSError) as error:
            return f"FAIL  {name}: {error}"
        finally:
            for _, client in suite.clients if suite else []:
                client.close()
            if host:
                host.close()


def main():
    """Do all tests. The exit code is 1 if a test fails."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("replay", type=os.path.abspath)
    parser.add_argument("hercules", type=os.path.abspath)
    parser.add_argument("--modules", type=os.path.abspath)
    parser.add_argument("--only", default="", help="do only the tests with this text in the name")
    arguments = parser.parse_args()
    names = [name for name in dir(Suite) if name.startswith("test_") and arguments.only in name]
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda name: run_test(name, arguments), names))
    print("\n".join(results))
    sys.exit(any(result.startswith("FAIL") for result in results))


if __name__ == "__main__":
    main()
