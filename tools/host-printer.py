#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""A host that sends print jobs to a 3270 or a 5250 printer session.

    tools/host-printer.py [--port PORT] [--tn3270 | --tn5250] [--pause SECONDS] JOB...

Each JOB is a file from core/tests/data/jobs. The host sends all jobs after
the start of the connection, and then it waits. With --tn3270, the host does
not use TN3270E. With --tn5250, the host is an IBM i system. Use this program
to examine printer sessions without a real host.
"""
import argparse
import re
import socket
import time

from host5250 import EOR, IAC, NEGOTIATION, SEND_TYPE, parse, read_commands

TN3270E, NEW_ENVIRON, SB, SE = 40, 39, 250, 240
# A BIND for a printer, without the sizes of a buffer.
BIND = "31 01 03 03 91 90 30 80 00 87 f8 87 00 02 80 00 00 00 00 00 00 00 00"


class Host:
    """The common part of the protocols."""

    COMMANDS = ("scs", "lu3")  # The commands in a job file with data for this host.

    def __init__(self, connection):
        self.connection = connection
        self.buffer = bytearray()

    def wait_for(self, pattern):
        """Wait for bytes from the terminal. Return the match and remove it."""
        while not (found := re.search(pattern, bytes(self.buffer), re.DOTALL)):
            data = self.connection.recv(4096)
            if not data:
                raise ConnectionError("The terminal ended the connection.")
            self.buffer += data
        del self.buffer[: found.end()]
        return found

    def record(self, data):
        """Send a record."""
        self.connection.sendall(data.replace(b"\xff", b"\xff\xff") + bytes([IAC, EOR]))

    def send_job(self, steps):
        """Send the records of a job file, and then the end of the job."""
        for command, argument in steps:
            if command in self.COMMANDS:
                self.send(command != "lu3", parse(argument))
        self.end_job()


class Tn3270eHost(Host):
    """TN3270E with the functions BIND-IMAGE, RESPONSES and SCS-CTL-CODES."""

    sequence = 0

    def start(self):
        """Do the negotiation. Return the name of the device."""
        self.connection.sendall(bytes([IAC, 253, TN3270E]))
        self.wait_for(rb"\xff\xfb\x28")
        self.connection.sendall(bytes([IAC, SB, TN3270E, 8, 2, IAC, SE]))
        request = self.wait_for(rb"\xff\xfa\x28\x02\x07([^\x00\x01\xff]+)(?:[\x00\x01]([^\xff]*))?\xff\xf0")
        device = request[2] or b"PRT00001"
        self.connection.sendall(bytes([IAC, SB, TN3270E, 2, 4]) + request[1] + b"\x01" + device + bytes([IAC, SE]))
        self.wait_for(rb"\xff\xfa\x28\x03\x07[^\xff]*\xff\xf0")
        self.connection.sendall(bytes([IAC, SB, TN3270E, 3, 7, 0, 2, 3, IAC, SE]))
        self.wait_for(rb"\xff\xfa\x28\x03\x04[^\xff]*\xff\xf0")
        self.enhanced(3, parse(BIND), 0)
        return device.decode()

    def enhanced(self, kind, data, response=2):
        """Send a record with a header. Wait for the answer if there is one."""
        self.record(bytes([kind, 0, response]) + self.sequence.to_bytes(2, "big") + data)
        self.sequence += 1
        if response:
            answer = self.wait_for(rb"\x02\x00(.)..(.)\xff\xef")
            if answer[1] != b"\x00":
                print("The printer refused a record. Cause:", answer[2].hex())

    def send(self, scs, data):
        """Send data of a job."""
        self.enhanced(1 if scs else 0, data)

    def end_job(self):
        """Tell the printer that the job is complete."""
        self.enhanced(8, b"")


class Tn3270Host(Host):
    """TN3270 for printers (RFC 1646)."""

    def start(self):
        """Do the negotiation. Return the name of the device."""
        self.connection.sendall(NEGOTIATION + SEND_TYPE)
        name = self.wait_for(rb"\xff\xfa\x18\x00([^\xff]+)\xff\xf0")[1].decode()
        time.sleep(0.5)
        return name

    def send(self, scs, data):
        """Send data of a job, and wait for the status of the printer."""
        self.record(b"\x00" + data if scs else data)
        status = self.wait_for(rb"\x01\x6c\xd9(..)\xff\xef")[1]
        if status != b"\x02\x00":
            print("The printer refused a record. Status:", status.hex())

    def end_job(self):
        """Tell the printer that the job is complete: Abort Output."""
        self.connection.sendall(bytes([IAC, 245]))


class Tn5250eHost(Host):
    """TN5250E with a printer device (RFC 4777)."""

    COMMANDS = ("scs5250",)
    FIRST, LAST = 0x10, 0x08
    flags = FIRST

    def start(self):
        """Do the negotiation. Return the name of the device."""
        self.connection.sendall(bytes([IAC, 253, NEW_ENVIRON]))
        self.wait_for(rb"\xff\xfb\x27")
        self.connection.sendall(bytes([IAC, SB, NEW_ENVIRON, 1, IAC, SE]))
        values = self.wait_for(rb"\xff\xfa\x27\x00((?:\xff\xff|[^\xff])*)\xff\xf0")[1]
        print("The settings of the printer:", values.replace(b"\x03", b" ").replace(b"\x01", b"=").decode("ascii", "replace"))
        self.connection.sendall(NEGOTIATION + SEND_TYPE)
        self.wait_for(rb"\xff\xfa\x18\x00([^\xff]+)\xff\xf0")
        time.sleep(0.5)
        name = re.search(rb"DEVNAME\x01([^\x00-\x03\xff]+)", values)
        device = name[1].decode() if name else "QPADEV0001"
        self.buffer.clear()
        self.record(bytes.fromhex("004912a090000560060020c0003d0000") +
                    f"I902TEST    {device:10}".encode("cp037") + bytes(35))
        return device

    def print_record(self, flags, data):
        """Send a print record, and wait until the printer is ready."""
        self.record((len(data) + 16).to_bytes(2, "big") + bytes([0x12, 0xA0, 1, 1, 10, flags, 0, 1]) + bytes(6) + data)
        self.wait_for(rb"\x00\x0a\x12\xa0\x01\x02\x04\x00\x00\x01\xff\xef")

    def send(self, scs, data):
        """Send data of a job."""
        self.print_record(self.flags, data)
        self.flags = 0

    def end_job(self):
        """Tell the printer that the job is complete: a null print record."""
        self.print_record(self.LAST, b"\x00")
        self.flags = self.FIRST


def main():
    """Read the arguments and serve one printer after the other."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--port", type=int, default=3287)
    protocol = parser.add_mutually_exclusive_group()
    protocol.add_argument("--tn3270", dest="host", action="store_const", const=Tn3270Host, default=Tn3270eHost,
                          help="do not use TN3270E")
    protocol.add_argument("--tn5250", dest="host", action="store_const", const=Tn5250eHost, help="use TN5250E")
    parser.add_argument("--pause", type=float, default=0, help="the time between two jobs")
    parser.add_argument("jobs", nargs="+")
    options = parser.parse_args()
    jobs = [read_commands(path) for path in options.jobs]
    with socket.create_server(("", options.port)) as server:
        print("The host waits on port", options.port, flush=True)
        while True:
            connection, _ = server.accept()
            with connection:
                try:
                    host = options.host(connection)
                    print("Connected:", host.start(), flush=True)
                    for job in jobs:
                        host.send_job(job)
                        time.sleep(options.pause)
                    print("All jobs are complete.", flush=True)
                    host.wait_for(rb"(?!)")
                except ConnectionError as error:
                    print(error, flush=True)


if __name__ == "__main__":
    main()
