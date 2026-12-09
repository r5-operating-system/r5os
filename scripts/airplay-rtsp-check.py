#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Crafted RTSP requests (and RTP packets) for airplay_server.

Checks the fixes for N1, N2, N3 and the request-body length of the network
and radio input audit (Dec 2026). Every step ends with an OPTIONS on a new
connection: airplay_server must still answer.

    airplay-rtsp-check.py [--host H] [--port P] [--udp] [--race N]
        [--monitor unix:PATH | --monitor tcp:HOST:PORT] [--netdev ID]

From the Windows or WSL host to QEMU usernet: start QEMU with
hostfwd=tcp::7000-:7000 and use --host 127.0.0.1. RTP goes to a UDP port the
server picks at SETUP, which usernet does not forward. With --udp, also give
--monitor (QEMU's HMP monitor, -monitor unix:PATH,server,nowait or
tcp:HOST:PORT,server,nowait): after every SETUP the script adds
"hostfwd_add [ID] udp::P-:P" for the announced port and removes the previous
one. --netdev names the user netdev when it has an id. Over a bridged LAN
--udp works without --monitor.
Exit status 0 when every step passed.
"""

import argparse
import base64
import os
import random
import re
import socket
import sys
import threading
import time


def request(host, port, text, timeout=5.0):
    """Sends one request on a new connection; returns the reply or None."""
    with socket.create_connection((host, port), timeout=timeout) as sock:
        sock.sendall(text.encode("latin-1"))
        return read_reply(sock)


def read_reply(sock):
    data = b""
    try:
        while b"\r\n\r\n" not in data:
            chunk = sock.recv(4096)
            if not chunk:
                break
            data += chunk
    except OSError:
        pass
    return data.decode("latin-1") if data else None


def status_of(reply):
    if not reply:
        return None
    match = re.match(r"RTSP/1\.0 (\d+)", reply)
    return int(match.group(1)) if match else None


def alive(host, port):
    reply = request(host, port, "OPTIONS * RTSP/1.0\r\nCSeq: 1\r\n\r\n")
    return status_of(reply) == 200


SDP_OK = ("v=0\r\no=check 0 0 IN IP4 127.0.0.1\r\ns=check\r\n"
    "c=IN IP4 127.0.0.1\r\nt=0 0\r\nm=audio 0 RTP/AVP 96\r\n"
    "a=rtpmap:96 AppleLossless\r\n"
    "a=fmtp:96 352 0 16 40 10 14 2 255 0 0 44100\r\n")


def announce(sdp, cseq=1):
    return ("ANNOUNCE rtsp://check/audio RTSP/1.0\r\nCSeq: %d\r\n"
        "Content-Type: application/sdp\r\nContent-Length: %d\r\n\r\n%s"
        % (cseq, len(sdp), sdp))


def session(sock, sdp):
    """ANNOUNCE, SETUP and RECORD on one connection; returns
    (record status, server_port)."""
    sock.sendall(announce(sdp).encode())
    if status_of(read_reply(sock)) != 200:
        return None, None
    sock.sendall(b"SETUP rtsp://check/audio RTSP/1.0\r\nCSeq: 2\r\n"
        b"Transport: RTP/AVP/UDP;unicast;mode=record\r\n\r\n")
    reply = read_reply(sock) or ""
    match = re.search(r"server_port=(\d+)", reply)
    port = int(match.group(1)) if match else None
    sock.sendall(b"RECORD rtsp://check/audio RTSP/1.0\r\nCSeq: 3\r\n\r\n")
    return status_of(read_reply(sock)), port


class Monitor:
    """QEMU HMP monitor: forwards the UDP port the receiver announces."""

    def __init__(self, spec, netdev):
        if spec.startswith("unix:"):
            self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self.sock.connect(spec[5:])
        elif spec.startswith("tcp:"):
            host, _, port = spec[4:].rpartition(":")
            self.sock = socket.create_connection((host, int(port)))
        else:
            raise SystemExit("--monitor wants unix:PATH or tcp:HOST:PORT")
        self.sock.settimeout(2)
        self.prefix = netdev + " " if netdev else ""
        self.port = 0
        self.lock = threading.Lock()
        self._command(None)

    def _command(self, line):
        if line is not None:
            self.sock.sendall((line + "\n").encode())
        data = b""
        try:
            while not data.endswith(b"(qemu) "):
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                data += chunk
        except socket.timeout:
            pass
        return data.decode("latin-1", "replace")

    def forward(self, port):
        with self.lock:
            if port == self.port:
                return
            self.close_forward()
            if port:
                reply = self._command("hostfwd_add %sudp::%d-:%d"
                    % (self.prefix, port, port))
                if "rror" in reply or "ould not" in reply:
                    print("  monitor: %s" % reply.strip().splitlines()[-2:])
                self.port = port

    def close_forward(self):
        if self.port:
            self._command("hostfwd_remove %sudp::%d" % (self.prefix,
                self.port))
            self.port = 0


def rtp_packet(seq, payload):
    header = bytes([0x80, 0x60, (seq >> 8) & 0xff, seq & 0xff,
        0, 0, 0, 0, 0x12, 0x34, 0x56, 0x78])
    return header + payload


def bad_frames():
    """ALAC frames that the old decoder trusted."""
    frames = []
    # Two channels, hassize, not compressed, 0x10000 samples (N2).
    bits = "001" + "0000" + "0" * 12 + "1" + "00" + "1" + format(0x10000, "032b")
    bits += "0" * (-len(bits) % 8)
    frames.append(int(bits, 2).to_bytes(len(bits) // 8, "big") + b"\0" * 64)
    # Two channels, compressed, three uncompressed bytes (sample size < 0).
    bits = "001" + "0000" + "0" * 12 + "0" + "11" + "0"
    bits += "0" * (-len(bits) % 8)
    frames.append(int(bits, 2).to_bytes(len(bits) // 8, "big") + b"\xff" * 32)
    # A frame of three bytes, and random ones.
    frames.append(b"\x20\x00\x00")
    for _ in range(64):
        frames.append(os.urandom(random.randint(1, 1400)))
    return frames


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=7000)
    parser.add_argument("--udp", action="store_true")
    parser.add_argument("--race", type=int, default=50,
        help="RECORD/TEARDOWN rounds against a streaming session")
    parser.add_argument("--monitor", default="",
        help="QEMU HMP monitor (unix:PATH or tcp:HOST:PORT) for --udp")
    parser.add_argument("--netdev", default="",
        help="id of the QEMU user netdev, when it has one")
    args = parser.parse_args()
    host, port = args.host, args.port
    monitor = None
    if args.udp and args.monitor:
        monitor = Monitor(args.monitor, args.netdev)

    def forward(rtp_port):
        if monitor is not None:
            monitor.forward(rtp_port)
    results = []

    def step(name, ok):
        ok = bool(ok) and alive(host, port)
        results.append(ok)
        print("%s  %s" % ("PASS" if ok else "FAIL", name))

    if not alive(host, port):
        print("FAIL  airplay_server does not answer OPTIONS on %s:%d"
            % (host, port))
        return 1

    # N1: a 64-byte challenge gets no Apple-Response; 16 bytes still does.
    long_challenge = base64.b64encode(os.urandom(64)).decode().rstrip("=")
    reply = request(host, port, "OPTIONS * RTSP/1.0\r\nCSeq: 2\r\n"
        "Apple-Challenge: %s\r\n\r\n" % long_challenge) or ""
    step("N1 64-byte Apple-Challenge refused",
        status_of(reply) == 200 and "Apple-Response" not in reply)
    short_challenge = base64.b64encode(os.urandom(16)).decode().rstrip("=")
    reply = request(host, port, "OPTIONS * RTSP/1.0\r\nCSeq: 3\r\n"
        "Apple-Challenge: %s\r\n\r\n" % short_challenge) or ""
    step("N1 16-byte Apple-Challenge still answered",
        "Apple-Response" in reply)

    # Request body: Content-Length near INT_MAX ends the connection. The old
    # server took it ("n + content < cap" overflowed) and read the body
    # past its 8 KB buffer.
    reply = None
    try:
        with socket.create_connection((host, port), timeout=5) as sock:
            sock.sendall(b"ANNOUNCE rtsp://check/audio RTSP/1.0\r\nCSeq: 4\r\n"
                b"Content-Length: 2147483647\r\n\r\n")
            time.sleep(0.3)
            sock.sendall(b"A" * 16384)
            reply = read_reply(sock)
    except OSError:
        pass
    step("Content-Length 2147483647 ends the connection", reply is None)

    # N2: a frame size of 0x40000001 in fmtp is refused at RECORD.
    with socket.create_connection((host, port), timeout=5) as sock:
        record, _ = session(sock, SDP_OK.replace("96 352 ", "96 1073741825 "))
    step("N2 fmtp frame size 0x40000001 refused (400)", record == 400)

    # A normal session still records.
    with socket.create_connection((host, port), timeout=5) as sock:
        record, rtp_port = session(sock, SDP_OK)
        step("normal ANNOUNCE/SETUP/RECORD (200)", record == 200)
        if args.udp and rtp_port:
            forward(rtp_port)
            udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            for seq, frame in enumerate(bad_frames()):
                udp.sendto(rtp_packet(seq, frame), (host, rtp_port))
            time.sleep(1)
            step("N2 crafted ALAC frames", True)

        # N3: RECORD and TEARDOWN from a second connection while packets
        # arrive. Every SETUP picks a new RTP port; the flood follows it.
        stop = threading.Event()
        target = [rtp_port]

        def flood():
            if not args.udp:
                return
            udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            seq = 0
            while not stop.is_set():
                if target[0]:
                    udp.sendto(rtp_packet(seq & 0xffff, os.urandom(600)),
                        (host, target[0]))
                seq += 1

        thread = threading.Thread(target=flood)
        thread.start()
        try:
            for i in range(args.race):
                with socket.create_connection((host, port), timeout=5) as two:
                    _, new_port = session(two, SDP_OK)
                    forward(new_port)
                    target[0] = new_port
                    time.sleep(0.05)
                    two.sendall(("TEARDOWN rtsp://check/audio RTSP/1.0\r\n"
                        "CSeq: %d\r\n\r\n" % (10 + i)).encode())
                    read_reply(two)
        finally:
            stop.set()
            thread.join()
            if monitor is not None:
                monitor.close_forward()
        step("N3 RECORD/TEARDOWN race (%d rounds%s)" % (args.race,
            ", with RTP" if args.udp else ""), True)

    failed = results.count(False)
    print("%d of %d steps passed" % (len(results) - failed, len(results)))
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
