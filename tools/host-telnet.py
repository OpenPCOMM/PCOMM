#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""A Telnet host that runs a program for each connection.

    tools/host-telnet.py [--port PORT] COMMAND...

The program gets the terminal type and the size of the window. Use this host
to examine a VT session, for example with the command vttest or bash. It
accepts connections only from this computer and has no password.
"""
import argparse
import fcntl
import os
import pty
import re
import select
import signal
import socket
import struct
import termios

# DO Terminal Type and Window Size, WILL Echo, and Suppress Go Ahead and
# Binary in the two directions. Then the request for the terminal type.
START = bytes.fromhex("fffd18 fffd1f fffb01 fffb03 fffd03 fffb00 fffd00 fffa1801fff0")
COMMAND = re.compile(rb"\xff(?:\xfa(.*?)(?<!\xff)(?:\xff\xff)*\xff\xf0|[\xfb-\xfe].|[\xf0-\xf9]|(\xff))", re.S)


class Session:
    """One connection with its program."""

    def __init__(self, link, command):
        """Ask for the terminal type, then start the program."""
        self.link, self.type, self.size, self.terminal = link, None, (24, 80), None
        link.sendall(START)
        typed = b""
        while self.type is None:
            typed += self.read()
        self.pid, self.terminal = pty.fork()
        if self.pid == 0:
            os.environ["TERM"] = self.type.lower()
            self.set_size(0)
            os.execvp(command[0], command)
        os.write(self.terminal, typed)

    def set_size(self, terminal):
        """Tell the program the size of the window."""
        fcntl.ioctl(terminal, termios.TIOCSWINSZ, struct.pack("HHHH", *self.size, 0, 0))

    def read(self):
        """Read from the connection. Do the commands and return the text."""
        data = self.link.recv(65536)
        if not data:
            raise EOFError

        def command(found):
            """Use one Telnet command."""
            option = (found[1] or b"").replace(b"\xff\xff", b"\xff")
            if option[:2] == b"\x18\x00":
                self.type = option[2:].decode("ascii")
            elif option[:1] == b"\x1f":
                self.size = struct.unpack(">HH", option[1:5])[::-1]
                if self.terminal is not None:
                    self.set_size(self.terminal)
            return b"\xff" if found[2] else b""

        return COMMAND.sub(command, data)

    def run(self):
        """Move the data until one side ends."""
        while True:
            for source in select.select([self.terminal, self.link], [], [])[0]:
                if source == self.link:
                    os.write(self.terminal, self.read())
                else:
                    self.link.sendall(os.read(self.terminal, 65536).replace(b"\xff", b"\xff\xff"))


def serve(link, command):
    """Run one session in its own process."""
    try:
        Session(link, command).run()
    except (EOFError, OSError):
        os._exit(0)


def main():
    """Wait for connections."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=2323)
    parser.add_argument("command", nargs=argparse.REMAINDER)
    options = parser.parse_args()
    signal.signal(signal.SIGCHLD, signal.SIG_IGN)
    with socket.create_server(("127.0.0.1", options.port)) as server:
        print(f"The host waits at port {options.port}.", flush=True)
        while True:
            link, _ = server.accept()
            if os.fork() == 0:
                serve(link, options.command or ["bash"])
            link.close()


if __name__ == "__main__":
    main()
