#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""A printer that answers IPP badly, for the print_server fix of N9 of the
network and radio input audit (Dec 2026).

    ipp-bad-printer.py --mode MODE [--port 8631]

Add it in R5 as an IPP printer at ipp://<this host>:<port>/ipp/print (in
QEMU usernet the host is 10.0.2.2). print_server polls it every 30 seconds
(R5PrinterStatus) and asks it when a job is printed. After each answer
print_server must still run (`ps | grep print_server`, same team id), and
the syslog has no crash. Modes:

  bare-lf    status line and headers end in a bare "\\n" (stack underflow)
  continue   60 "HTTP/1.1 100 Continue" answers in a row (recursion)
  redirect   302 to another host, then 302 to itself 20 times
  truncated  200 with an IPP attribute cut off in its name (uninitialized
             memory into the attribute)
  biglen     200 with an attribute name length of 0x8000 (negative short)
  good       a short valid answer: idle, "R5 check" (must still work)
"""

import argparse
import socket
import struct
import sys


def ipp_header(status=0):
    # version 2.0, status, request id 1, operation attributes tag
    return struct.pack(">BBHI", 2, 0, status, 1) + b"\x01"


def attribute(tag, name, value):
    return (bytes([tag]) + struct.pack(">H", len(name)) + name
        + struct.pack(">H", len(value)) + value)


def http(status, body=b"", extra=b""):
    head = (b"HTTP/1.1 " + status + b"\r\nConnection: close\r\n"
        b"Content-Type: application/ipp\r\n" + extra
        + b"Content-Length: " + str(len(body)).encode() + b"\r\n\r\n")
    return head + body


def answer(mode, port, round_):
    if mode == "bare-lf":
        return b"HTTP/1.1 200 OK\n\nConnection: close\n\n"
    if mode == "continue":
        return b"HTTP/1.1 100 Continue\r\n\r\n" * 60
    if mode == "redirect":
        if round_ == 0:
            return http(b"302 Found", extra=b"Location: "
                b"ipp://198.51.100.7:631/ipp/print\r\n")
        return http(b"302 Found", extra=("Location: ipp://127.0.0.1:%d/"
            "ipp/print%d\r\n" % (port, round_)).encode())
    if mode == "truncated":
        body = ipp_header() + b"\x41" + struct.pack(">H", 200) + b"print"
        return http(b"200 OK", body)
    if mode == "biglen":
        body = ipp_header() + b"\x41" + struct.pack(">H", 0x8000) + b"x" * 64
        return http(b"200 OK", body)
    if mode == "good":
        body = (ipp_header()
            + attribute(0x47, b"attributes-charset", b"utf-8")
            + attribute(0x48, b"attributes-natural-language", b"en")
            + b"\x04"
            + attribute(0x23, b"printer-state", struct.pack(">i", 3))
            + attribute(0x41, b"printer-state-message", b"R5 check")
            + b"\x03")
        return http(b"200 OK", body)
    raise ValueError(mode)


def read_request(conn):
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = conn.recv(4096)
        if not chunk:
            return data
        data += chunk
    head, _, rest = data.partition(b"\r\n\r\n")
    length = 0
    for line in head.split(b"\r\n"):
        if line.lower().startswith(b"content-length:"):
            length = int(line.split(b":", 1)[1].strip() or 0)
    while len(rest) < length:
        chunk = conn.recv(4096)
        if not chunk:
            break
        rest += chunk
    return head


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode", required=True, choices=["bare-lf",
        "continue", "redirect", "truncated", "biglen", "good"])
    parser.add_argument("--port", type=int, default=8631)
    args = parser.parse_args()

    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("0.0.0.0", args.port))
    server.listen(4)
    print("ipp-bad-printer: %s on port %d" % (args.mode, args.port))
    round_ = 0
    while True:
        conn, peer = server.accept()
        with conn:
            head = read_request(conn)
            line = head.split(b"\r\n", 1)[0].decode("latin-1", "replace")
            print("%s %s -> %s round %d" % (peer[0], line, args.mode, round_))
            try:
                conn.sendall(answer(args.mode, args.port, round_))
            except OSError as error:
                print("  send: %s" % error)
        round_ = (round_ + 1) % 21


if __name__ == "__main__":
    sys.exit(main())
