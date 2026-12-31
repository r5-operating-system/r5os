#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""A made-up TV, to test "Play on" without a device (docs/design/CHROMECAST.md).

It answers like a Cast device as far as cast_server needs: it starts the player,
fetches the file over HTTP, and then plays time. It shows no picture, and what a
real TV does can differ. The mDNS search is not part of it: write the address
in ~/config/settings/r5_cast_devices in R5, one line for each device:

    10.0.2.2 8009 Test TV

In QEMU's own network nothing gets in to R5 by itself. Start QEMU with
"-monitor unix:/path/to/socket,server,nowait" and give that socket with
--qemu-monitor; the port that R5 opened is then passed on.

  --fail unplayable    refuses each film and song, as a TV that can't play it
  --fail late          starts to load each film and song, and then refuses it
  --fail silent        does not answer the LAUNCH
  --vanish SECONDS     goes away without a word, so long after a film starts
  --take SECONDS       something else takes the TV, so long after a film starts
  --length SECONDS     how long a film is (120)
"""

import argparse
import json
import os
import re
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse

SPACE = "urn:x-cast:com.google.cast."
PLAYER = "CC1AD845"


def log(*words):
    print(time.strftime("%H:%M:%S"), *words, flush=True)


def varint(value):
    data = b""
    while value > 127:
        data += bytes([value & 127 | 128])
        value >>= 7
    return data + bytes([value])


def read_varint(data, at):
    value = shift = 0
    while True:
        byte = data[at]
        at += 1
        value |= (byte & 127) << shift
        shift += 7
        if byte < 128:
            return value, at


def pack(source, destination, space, text):
    body = b"\x08\x00"
    for field, value in ((2, source), (3, destination), (4, space)):
        value = value.encode()
        body += bytes([field << 3 | 2]) + varint(len(value)) + value
    text = text.encode()
    body += b"\x28\x00\x32" + varint(len(text)) + text
    return struct.pack(">I", len(body)) + body


def unpack(body):
    fields, at = {}, 0
    while at < len(body):
        tag, at = read_varint(body, at)
        if tag & 7 == 0:
            fields[tag >> 3], at = read_varint(body, at)
        elif tag & 7 == 2:
            size, at = read_varint(body, at)
            fields[tag >> 3] = body[at:at + size].decode()
            at += size
        else:
            raise ValueError("unknown kind of field")
    return fields


def fetch(url, monitor):
    """Gets the file as a TV does: the start with a range, then all of it."""
    parts = urllib.parse.urlsplit(url)
    host, port = parts.hostname, parts.port
    if monitor:
        with socket.socket(socket.AF_UNIX) as control:
            control.connect(monitor)
            control.sendall(b"hostfwd_add tcp:127.0.0.1:%d-:%d\n"
                            % (port, port))
            time.sleep(0.5)
        host = "127.0.0.1"
    total = 0
    for wanted in ("bytes=0-1023", None):
        request = f"GET {parts.path} HTTP/1.1\r\nHost: {parts.netloc}\r\n"
        if wanted:
            request += f"Range: {wanted}\r\n"
        with socket.create_connection((host, port), 10) as connection:
            connection.sendall((request + "Connection: close\r\n\r\n").encode())
            data = b""
            while b"\r\n\r\n" not in data:
                piece = connection.recv(65536)
                if not piece:
                    raise OSError("no whole answer")
                data += piece
            head, body = data.split(b"\r\n\r\n", 1)
            status = int(head.split()[1])
            length = int(re.search(rb"(?i)content-length: *(\d+)",
                                   head).group(1))
            if status != (206 if wanted else 200):
                raise OSError(f"answer {status}")
            total = len(body)
            while total < length:
                piece = connection.recv(65536)
                if not piece:
                    raise OSError(f"{total} of {length} bytes")
                total += len(piece)
    return total


class Receiver:
    """One connection."""

    def __init__(self, connection, options):
        self.connection = connection
        self.options = options
        self.lock = threading.RLock()
        self.running = False
        self.application = (PLAYER, "session-1", "player-1")
        self.media = None
        self.media_id = 0
        self.volume, self.muted = 0.4, False
        self.over = False

    def send(self, space, message, source="receiver-0", to="*"):
        if message["type"] != "PONG":
            log("->", message["type"], message.get("reason", ""))
        with self.lock:
            self.connection.sendall(pack(source, to, SPACE + space,
                                         json.dumps(message)))

    def receiver_status(self, request=0):
        status = {"volume": {"level": self.volume, "muted": self.muted}}
        if self.running:
            app, session, transport = self.application
            status["applications"] = [{
                "appId": app, "sessionId": session,
                "transportId": transport, "displayName": "Test player",
                "namespaces": [{"name": SPACE + "media"}]}]
        self.send("receiver", {"type": "RECEIVER_STATUS",
                               "requestId": request, "status": status})

    def position(self):
        media = self.media
        if media["state"] == "PLAYING":
            return min(media["at"] + time.time() - media["since"],
                       media["length"])
        return media["at"]

    def media_status(self, request=0, reason=None):
        media = self.media
        entry = {"mediaSessionId": self.media_id, "playbackRate": 1,
                 "playerState": media["state"],
                 "currentTime": self.position(),
                 "volume": {"level": 1, "muted": False}}
        if media["length"]:
            entry["media"] = {"duration": media["length"]}
        if reason:
            entry["idleReason"] = reason
        self.send("media", {"type": "MEDIA_STATUS", "requestId": request,
                            "status": [entry]}, "player-1")

    def load(self, message):
        kind = message["media"]["contentType"]
        url = message["media"]["contentId"]
        log("   load", kind, "at", message.get("currentTime", 0))
        picture = kind.startswith("image/")
        try:
            if self.options.fail == "unplayable" and not picture:
                raise OSError("told to refuse it")
            size = fetch(url, self.options.qemu_monitor)
            log("   fetched", size, "bytes")
        except (OSError, AttributeError) as error:
            log("   not played:", error)
            self.send("media", {"type": "LOAD_FAILED",
                                "requestId": message["requestId"]}, "player-1")
            return
        with self.lock:
            self.media_id += 1
            self.media = {"state": "PLAYING",
                          "length": 0 if picture else self.options.length,
                          "at": message.get("currentTime", 0) or 0,
                          "since": time.time()}
            if self.options.fail != "late" or picture:
                self.media_status(message["requestId"])
            if self.options.fail == "late" and not picture:
                self.media["state"] = "BUFFERING"
                self.media_status(message["requestId"])
                log("   told to refuse it now")
                self.send("media", {"type": "LOAD_FAILED",
                                    "requestId": message["requestId"]},
                          "player-1")
                return
        if not picture:
            threading.Thread(target=self.play, args=(self.media_id,),
                             daemon=True).start()

    def play(self, media_id):
        started = time.time()
        while not self.over and self.media_id == media_id:
            time.sleep(0.2)
            with self.lock:
                if self.media_id != media_id or self.media["state"] == "IDLE":
                    return
                passed = time.time() - started
                if self.options.vanish and passed > self.options.vanish:
                    log("   gone")
                    self.over = True
                    return
                if self.options.take and passed > self.options.take:
                    log("   something else takes the TV")
                    self.application = ("OTHER", "session-2", "player-2")
                    self.receiver_status()
                    self.send("tp.connection",
                              {"type": "CLOSE"}, "player-1")
                    return
                if self.position() >= self.media["length"]:
                    self.media["state"] = "IDLE"
                    self.media_status(reason="FINISHED")

    def handle(self, space, message):
        kind = message.get("type")
        request = message.get("requestId", 0)
        if kind == "PING":
            self.send("tp.heartbeat", {"type": "PONG"})
            return
        log("<-", kind, {key: value for key, value in message.items()
                         if key in ("currentTime", "volume")} or "")
        if space.endswith("receiver"):
            if kind == "LAUNCH":
                if self.options.fail == "silent":
                    return
                self.running = True
            elif kind == "STOP":
                self.running = False
            elif kind == "SET_VOLUME":
                self.volume = message["volume"].get("level", self.volume)
                self.muted = message["volume"].get("muted", self.muted)
            self.receiver_status(request)
        elif space.endswith("media"):
            if kind == "LOAD":
                threading.Thread(target=self.load, args=(message,),
                                 daemon=True).start()
                return
            if self.media is None:
                return
            with self.lock:
                at = self.position()
                reason = None
                if kind == "PLAY":
                    self.media["state"] = "PLAYING"
                elif kind == "PAUSE":
                    self.media["state"] = "PAUSED"
                elif kind == "SEEK":
                    at = message["currentTime"]
                elif kind == "STOP":
                    self.media["state"], reason = "IDLE", "CANCELLED"
                self.media["at"], self.media["since"] = at, time.time()
                self.media_status(request, reason)

    def read(self, size):
        data = b""
        while len(data) < size:
            piece = self.connection.recv(size - len(data))
            if not piece:
                raise EOFError
            data += piece
        return data

    def run(self):
        while not self.over or self.options.vanish:
            size = struct.unpack(">I", self.read(4))[0]
            if size > 65536:
                raise ValueError("message too large")
            fields = unpack(self.read(size))
            if not self.over:
                self.handle(fields[4], json.loads(fields[6]))


def serve(connection, context, options):
    receiver = None
    try:
        receiver = Receiver(context.wrap_socket(connection, server_side=True),
                            options)
        log("connected")
        receiver.run()
    except (EOFError, OSError, ValueError, KeyError, IndexError) as error:
        log("closed", type(error).__name__, error)
    finally:
        if receiver:
            receiver.over = True
        connection.close()


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--address", default="127.0.0.1",
                        help="where to listen (only this computer)")
    parser.add_argument("--port", type=int, default=8009)
    parser.add_argument("--qemu-monitor")
    parser.add_argument("--fail", choices=("unplayable", "late", "silent"))
    parser.add_argument("--vanish", type=float)
    parser.add_argument("--take", type=float)
    parser.add_argument("--length", type=float, default=120)
    options = parser.parse_args()

    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    with tempfile.TemporaryDirectory() as folder:
        key = os.path.join(folder, "key.pem")
        certificate = os.path.join(folder, "certificate.pem")
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048",
                        "-nodes", "-days", "2", "-subj", "/CN=test",
                        "-keyout", key, "-out", certificate], check=True,
                       stderr=subprocess.DEVNULL)
        context.load_cert_chain(certificate, key)

    with socket.create_server((options.address, options.port)) as server:
        log("listening on", options.address, options.port)
        while True:
            connection, _ = server.accept()
            threading.Thread(target=serve, args=(connection, context, options),
                             daemon=True).start()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        pass
