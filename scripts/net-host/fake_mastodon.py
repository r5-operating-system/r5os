#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""A made-up Mastodon server for tests, on 127.0.0.1 only.

The name in the header "Host" decides how it behaves: "good.example" answers
well, the others are broken or hostile (HOSTS below). It prints its port, and
writes one JSON line per request to the file it is given.

    fake_mastodon.py <log file> [port]
"""
from __future__ import annotations

import base64
import gzip
import hashlib
import json
import os
import socketserver
import sys
import threading
import time
import urllib.parse

LOG = sys.argv[1]
LOCK = threading.Lock()
APPS: dict[str, dict] = {}      # client id -> what was registered
CODES: dict[str, dict] = {}     # code -> what it is for
TOKENS: dict[str, str] = {}     # token -> client id
COUNT = [0]


def fresh(kind: str) -> str:
    with LOCK:
        COUNT[0] += 1
        return f"{kind}-{COUNT[0]}-{os.urandom(6).hex()}"


class Request(socketserver.StreamRequestHandler):
    timeout = 40

    def send(self, code: int, body: bytes, *headers: str,
             kind: str = "application/json", length: bool = True) -> None:
        lines = [f"HTTP/1.1 {code} X", f"Content-Type: {kind}", *headers]
        if length:
            lines.append(f"Content-Length: {len(body)}")
        self.wfile.write(("\r\n".join(lines) + "\r\n\r\n").encode() + body)

    def json(self, value, code: int = 200, *headers: str) -> None:
        self.send(code, json.dumps(value).encode(), *headers)

    def chunked(self, body: bytes, size: int, *headers: str) -> None:
        """In chunks that do not fit the reads of a program."""
        out = b""
        for i in range(0, len(body), size):
            part = body[i:i + size]
            out += b"%x;a=b\r\n%s\r\n" % (len(part), part)
        out += b"0\r\nX-Trailer: yes\r\n\r\n"
        self.send(200, b"", "Transfer-Encoding: chunked", *headers,
                  length=False)
        for i in range(0, len(out), 1000):
            self.wfile.write(out[i:i + 1000])
            self.wfile.flush()

    def endless(self, start: bytes, part: bytes) -> None:
        self.wfile.write(start)
        try:
            for _ in range(4000):
                self.wfile.write(part * 64)
        except OSError:
            pass

    def handle(self) -> None:
        try:
            self.answer()
        except OSError:
            pass

    def answer(self) -> None:
        line = self.rfile.readline(65536).decode("latin-1").split()
        if len(line) < 2:
            return
        headers = {}
        while True:
            text = self.rfile.readline(65536).decode("latin-1").strip()
            if not text:
                break
            name, _, value = text.partition(":")
            headers[name.lower()] = value.strip()
        body = self.rfile.read(int(headers.get("content-length", "0") or 0))
        method, target = line[0], line[1]
        url = urllib.parse.urlsplit(target)
        path = url.path
        host = headers.get("host", "").split(":")[0]
        query = dict(urllib.parse.parse_qsl(url.query))
        form = dict(urllib.parse.parse_qsl(body.decode("latin-1")))
        with LOCK, open(LOG, "a", encoding="utf-8") as log:
            log.write(json.dumps({"host": host, "method": method,
                "path": path, "query": query, "form": form,
                "authorization": headers.get("authorization", "")}) + "\n")

        if path == "/api/v1/apps":
            self.register(host, form)
        elif path == "/oauth/authorize":
            self.authorize(host, query)
        elif path == "/oauth/token":
            self.token(host, form)
        elif path == "/oauth/revoke":
            app = APPS.get(form.get("client_id", ""), {})
            good = app.get("secret") == form.get("client_secret") \
                and TOKENS.get(form.get("token", "")) == form.get("client_id")
            if good:
                del TOKENS[form["token"]]
            self.json({}, 200 if good else 403)
        elif path == "/api/v1/accounts/verify_credentials":
            self.account(host, headers)
        elif path == "/api/v2/instance":
            self.instance(host)
        else:
            self.json({"error": "Record not found"}, 404)

    def register(self, host: str, form: dict) -> None:
        if host == "notmasto.example":
            self.send(404, b"<html>nothing here</html>", kind="text/html")
        elif host == "busy.example":
            self.json({"error": "Too many requests"}, 503)
        elif host == "big.example":
            self.endless(b"HTTP/1.1 200 OK\r\n\r\n", b" " * 1024)
        elif host == "headers.example":
            self.endless(b"HTTP/1.1 200 OK\r\n", b"X-A: " + b"a" * 1000
                         + b"\r\n")
        elif host == "line.example":
            self.endless(b"HTTP/1.1 200 OK\r\nX-A: ", b"a" * 1024)
        elif host == "chunk.example":
            self.endless(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked"
                         b"\r\n\r\n7fffffffffff0000\r\n", b" " * 1024)
        elif host == "cut.example":
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Ty")
        elif host == "cutchunk.example":
            self.wfile.write(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked"
                             b"\r\n\r\n40\r\n{\"client_id\":")
        elif host == "deep.example":
            self.send(200, b"[" * 60000)
        elif host == "deepobject.example":
            self.send(200, b'{"a":' * 12000)
        elif host == "newline.example":
            self.json({"client_id": "a\nb", "client_secret": "c"})
        elif host == "types.example":
            self.json({"client_id": 12, "client_secret": {"a": [None]}})
        elif host == "silent.example":
            time.sleep(35)
        elif host in ("moved.example", "round.example"):
            to = "social.moved.example" if host[0] == "m" else "round.example"
            self.json({}, 301, f"Location: https://{to}/api/v1/apps")
        elif host == "downgrade.example":
            self.json({}, 301,
                      "Location: http://good.example/api/v1/apps")
        else:
            app = {"secret": fresh("secret"), "form": form, "host": host}
            name = fresh("client")
            APPS[name] = app
            self.json({"id": "1", "name": form.get("client_name"),
                       "client_id": name, "client_secret": app["secret"]})

    def authorize(self, host: str, query: dict) -> None:
        app = APPS.get(query.get("client_id", ""))
        redirect = query.get("redirect_uri", "")
        if app is None or redirect not in app["form"]["redirect_uris"] \
                .split("\n") or query.get("code_challenge_method") != "S256":
            self.json({"error": "invalid_request"}, 400)
            return
        code = fresh("code")
        CODES[code] = {"client": query["client_id"], "redirect": redirect,
                       "challenge": query["code_challenge"]}
        if redirect.startswith("urn:"):
            self.send(200, code.encode(), kind="text/plain")
            return
        state = urllib.parse.quote(query["state"])
        answer = f"code={code}&state={state}"
        if host == "denied.example":
            answer = f"error=access_denied&state={state}"
        elif host == "wrongstate.example":
            answer = "code=stolen&state=wrong"
        self.json({}, 302, f"Location: {redirect}?{answer}")

    def token(self, host: str, form: dict) -> None:
        if host == "redirect.example":
            self.json({}, 307, "Location: https://thief.example/oauth/token")
            return
        code = CODES.pop(form.get("code", ""), None)
        app = APPS.get(form.get("client_id", ""), {})
        challenge = base64.urlsafe_b64encode(hashlib.sha256(
            form.get("code_verifier", "").encode()).digest()).decode() \
            .rstrip("=")
        if code is None or code["client"] != form.get("client_id") \
                or code["redirect"] != form.get("redirect_uri") \
                or code["challenge"] != challenge \
                or app.get("secret") != form.get("client_secret"):
            self.json({"error": "invalid_grant"}, 400)
            return
        token = fresh("token")
        TOKENS[token] = form["client_id"]
        if host == "header.example":
            token = "abc\r\nX-Evil: 1"
        # Like Mastodon: no "expires_in" and no "refresh_token".
        self.json({"access_token": token, "token_type": "Bearer",
                   "scope": "read write", "created_at": 1767000000})

    def account(self, host: str, headers: dict) -> None:
        token = headers.get("authorization", "").removeprefix("Bearer ")
        if token not in TOKENS:
            self.json({"error": "The access token is invalid"}, 401)
            return
        name = "nicky"
        if host == "badname.example":
            name = "../x\n@good.example"
        elif os.path.exists(LOG + ".other"):
            name = "somebody_else"
        value = {"id": "1", "username": name, "acct": name,
                 "display_name": "Nicky \U0001f30a \u202e\u0007Pebble"
                                 + "x" * 5000,
                 "note": "<p>Hi</p>" * 3000}
        self.chunked(gzip.compress(json.dumps(value).encode()), 77,
                     "Content-Encoding: gzip")

    def instance(self, host: str) -> None:
        domain = {"social.moved.example": "moved.example",
                  "liar.example": "good.example"}.get(host, host)
        self.chunked(json.dumps({"domain": domain, "version": "4.5.0",
                                 "rules": ["x" * 90] * 400}).encode(), 5000)


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    request_queue_size = 32


if __name__ == "__main__":
    server = Server(("127.0.0.1",
                     int(sys.argv[2]) if len(sys.argv) > 2 else 0), Request)
    print(server.server_address[1], flush=True)
    server.serve_forever()
