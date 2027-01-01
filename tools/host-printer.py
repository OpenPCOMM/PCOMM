#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""A 3270 host that sends print jobs to a printer session.

    tools/host-printer.py [--port PORT] [--tn3270] [--pause SECONDS] JOB...

Each JOB is a file from core/tests/data/jobs. The host sends all jobs after
the start of the connection, and then it waits. With --tn3270, the host does
not use TN3270E. Use it to examine printer sessions without a mainframe.
"""
import argparse
import re
import socket
import time

from host5250 import EOR, IAC, NEGOTIATION, SEND_TYPE, parse, read_commands

TN3270E, SB, SE = 40, 250, 240
# A BIND for a printer, without the sizes of a buffer.
BIND = "31 01 03 03 91 90 30 80 00 87 f8 87 00 02 80 00 00 00 00 00 00 00 00"


class Host:
    """The common part of the two protocols."""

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
            if command in ("scs", "lu3"):
                self.send(command == "scs", parse(argument))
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


def main():
    """Read the arguments and serve one printer after the other."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--port", type=int, default=3287)
    parser.add_argument("--tn3270", action="store_true", help="do not use TN3270E")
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
                    host = (Tn3270Host if options.tn3270 else Tn3270eHost)(connection)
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
