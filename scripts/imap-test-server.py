#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""A small IMAP server to test R5's mail_daemon against. Not for real mail.

Plain text on 127.0.0.1, folders in memory, every user name and password is
accepted. A QEMU guest with user networking reaches it at 10.0.2.2, when it
runs on the same system as QEMU:

  python3 scripts/imap-test-server.py --port 1143

In R5, add the account in the E-mail preferences (Settings > Online accounts
only takes encrypted servers): IMAP, server 10.0.2.2:1143, unencrypted.

Every command and answer is printed, and after each change a STATE line with
the UIDs of every folder ("d" behind a UID: marked \\Deleted):

  STATE Inbox: 1 2 4 | Archive: 101 | Trash: 201

Switches turn off what a server may not have: --no-move, --no-uidplus (also
no COPYUID and APPENDUID), --no-special-use. All folders have the same
UIDVALIDITY, as on many servers; --different-uidvalidity changes that.

Commands on standard input, one a line:
  show                          the STATE line
  add <folder>                  a new message arrives
  delete <folder> <uid>|all     a message is removed for good
  move <folder> <uid> <folder>  as another mail program would
  renew <folder>                a new UIDVALIDITY, and the messages in reverse
                                order, so that the old UIDs are of others
  quit

--self-test talks to the server the way the add-on does, and checks it.
"""
from __future__ import annotations

import argparse
import re
import select
import socket
import sys
import threading
import time

LITERAL = re.compile(rb"\{(\d+)\}\r\n$")
MAX_LITERAL = 64 * 1024 * 1024


class Message:
    def __init__(self, uid: int, data: bytes, flags: set[str]) -> None:
        self.uid = uid
        self.data = data
        self.flags = flags

    def header(self) -> bytes:
        return self.data[:self.data.index(b"\r\n\r\n") + 4]

    def text(self) -> bytes:
        return self.data[len(self.header()):]

    def field(self, name: str) -> str:
        unfolded = re.sub(rb"\r\n[ \t]+", b" ", self.header())
        for line in unfolded.split(b"\r\n"):
            key, _, value = line.partition(b":")
            if key.strip().lower() == name.lower().encode():
                return value.strip().decode("utf-8", "replace")
        return ""


class Folder:
    def __init__(self, name: str, validity: int, next_uid: int,
            attribute: str = "") -> None:
        self.name = name
        self.validity = validity
        self.next_uid = next_uid
        self.attribute = attribute
        self.messages: list[Message] = []

    def add(self, data: bytes, flags: set[str]) -> int:
        uid = self.next_uid
        self.next_uid += 1
        self.messages.append(Message(uid, data, set(flags)))
        return uid

    def renew(self) -> None:
        self.validity += 5000
        first = self.messages[0].uid if self.messages else 1
        self.messages.reverse()
        for uid, message in enumerate(self.messages, first):
            message.uid = uid
        self.next_uid = first + len(self.messages)

    def find(self, uid: int) -> Message | None:
        return next((m for m in self.messages if m.uid == uid), None)


def make_message(number: int) -> bytes:
    """Message 2 has its Message-ID on a folded line, message 3 has none."""
    lines = [f"From: Sender {number} <sender{number}@example.com>",
        "To: tester@example.com", f"Subject: Test message {number}",
        f"Date: Mon, 21 Dec 2026 10:{number % 60:02}:00 +0100"]
    if number == 2:
        lines += ["Message-ID:", f" <message-{number}@example.com>"]
    elif number != 3:
        lines.append(f"Message-ID: <message-{number}@example.com>")
    lines += ["MIME-Version: 1.0", "Content-Type: text/plain; charset=utf-8",
        "", f"This is the text of message {number}.", ""]
    return "\r\n".join(lines).encode()


class Store:
    """The folders. Everything is done with the lock held."""

    def __init__(self, options: argparse.Namespace) -> None:
        self.options = options
        self.lock = threading.RLock()
        self.folders: dict[str, Folder] = {}
        self.created = 0
        self.arrived = options.messages
        self.headers_sent = 0
        self.dropped = False
        for name, attribute in (("INBOX", ""), ("Archive", "\\Archive"),
                ("Trash", "\\Trash")):
            self.create(name, attribute)
        for number in range(1, options.messages + 1):
            self.folders["INBOX"].add(make_message(number), set())

    def create(self, name: str, attribute: str = "") -> None:
        different = self.created if self.options.different_uidvalidity else 0
        # Each folder counts from its own number, so a UID in the log says
        # which folder it is from.
        self.folders[name] = Folder(name, 1000 + different,
            self.created * 10000 + 1, attribute)
        self.created += 1

    def get(self, name: str) -> Folder | None:
        return self.folders.get("INBOX" if name.upper() == "INBOX" else name)

    def state(self) -> str:
        parts = []
        for folder in self.folders.values():
            uids = [str(m.uid) + ("d" if "\\Deleted" in m.flags else "")
                for m in folder.messages]
            if len(uids) > 20:
                uids = uids[:10] + [f"... ({len(uids)})"] + uids[-3:]
            parts.append(f"{folder.name}: {' '.join(uids) or '-'}")
        return "STATE " + " | ".join(parts)


print_lock = threading.Lock()


def log(text: str) -> None:
    with print_lock:
        print(f"{time.strftime('%H:%M:%S')} {text}", flush=True)


class Quit(Exception):
    pass


class No(Exception):
    pass


class Bad(Exception):
    pass


def tokenize(data: bytes) -> list:
    """Atoms and strings as str, a literal as bytes, a list as list."""
    stack: list[list] = [[]]
    position = 0
    while position < len(data):
        char = data[position:position + 1]
        if char in b" \r\n":
            position += 1
        elif char == b"(":
            stack.append([])
            position += 1
        elif char == b")":
            if len(stack) < 2:
                raise Bad("unexpected )")
            done = stack.pop()
            stack[-1].append(done)
            position += 1
        elif char == b'"':
            value = b""
            position += 1
            while data[position:position + 1] != b'"':
                if position >= len(data):
                    raise Bad("open string")
                if data[position:position + 1] == b"\\":
                    position += 1
                value += data[position:position + 1]
                position += 1
            position += 1
            stack[-1].append(value.decode("utf-8", "replace"))
        elif match := re.match(rb"\{(\d+)\}\r\n", data[position:]):
            position += match.end()
            size = int(match.group(1))
            stack[-1].append(data[position:position + size])
            position += size
        else:
            # BODY.PEEK[HEADER.FIELDS (a b)] is not used by the add-on.
            match = re.match(rb"[^ ()\"\r\n]+", data[position:])
            assert match is not None
            stack[-1].append(match.group().decode("utf-8", "replace"))
            position += match.end()
    if len(stack) != 1:
        raise Bad("open list")
    return stack[0]


def parse_set(text: str, highest: int) -> list[tuple[int, int]]:
    ranges = []
    for part in text.split(","):
        first, _, last = part.partition(":")
        try:
            low = highest if first == "*" else int(first)
            high = low if not last else highest if last == "*" else int(last)
        except ValueError:
            raise Bad(f"bad set {text}") from None
        ranges.append((min(low, high), max(low, high)))
    return ranges


def uid_list(uids: list[int]) -> str:
    """12 13 14 17 -> 12:14,17"""
    parts: list[list[int]] = []
    for uid in uids:
        if parts and uid == parts[-1][1] + 1:
            parts[-1][1] = uid
        else:
            parts.append([uid, uid])
    return ",".join(str(a) if a == b else f"{a}:{b}" for a, b in parts)


def quote(name: str) -> str:
    return '"' + name.replace("\\", "\\\\").replace('"', '\\"') + '"'


class Connection:
    def __init__(self, sock: socket.socket, store: Store, number: int) -> None:
        self.sock = sock
        self.reader = sock.makefile("rb")
        self.store = store
        self.options = store.options
        self.name = f"[{number}]"
        self.folder: Folder | None = None
        # What this client was told: the UIDs by sequence number.
        self.known: list[int] = []

    # #pragma mark - reading and writing

    def send(self, line: str, data: bytes | None = None,
            end: str = "") -> None:
        log(f"{self.name} S: {line}"
            + (f" <{len(data)} bytes>{end}" if data is not None else ""))
        raw = line.encode()
        if data is not None:
            raw += b" {%d}\r\n" % len(data) + data + end.encode()
        self.sock.sendall(raw + b"\r\n")

    def read_command(self) -> bytes:
        data = b""
        while True:
            line = self.reader.readline(1024 * 1024)
            if not line:
                raise Quit
            data += line
            match = LITERAL.search(line)
            if match is None:
                return data
            size = int(match.group(1))
            if size > MAX_LITERAL:
                raise Quit
            self.send("+ Ready")
            literal = self.reader.read(size)
            if len(literal) != size:
                raise Quit
            data += literal

    def run(self) -> None:
        log(f"{self.name} connected")
        try:
            self.send("* OK R5 IMAP test server")
            while True:
                self.handle(self.read_command())
        except (Quit, OSError):
            pass
        finally:
            log(f"{self.name} disconnected")
            self.reader.close()
            self.sock.close()

    def handle(self, data: bytes) -> None:
        text = data.split(b"\r\n")[0].decode("utf-8", "replace")
        tag, _, rest = text.partition(" ")
        command = rest.partition(" ")[0].upper()
        log(f"{self.name} C: " + (f"{tag} LOGIN <hidden>"
            if command == "LOGIN" else text))
        try:
            arguments = tokenize(data)[2:]
            uid = command == "UID"
            if uid:
                command = str(arguments.pop(0)).upper()
            method = getattr(self, ("uid_" if uid else "do_")
                + command.lower(), None)
            if method is None:
                raise Bad("unknown command")
            if command == "FETCH" and not uid and self.options.slow_check:
                # The list of messages, in parts of 500.
                log(f"{self.name} PAUSE")
                time.sleep(self.options.slow_check)
            with self.store.lock:
                before = self.store.state()
                answer = method(*arguments)
                if self.store.state() != before:
                    log(self.store.state())
                if command != "FETCH":
                    self.report_changes()
            if command == "IDLE":
                self.idle()
            self.send(f"{tag} OK {answer or 'Done'}")
            if command == "LOGOUT":
                raise Quit
        except No as error:
            self.send(f"{tag} NO {error}")
        except (Bad, TypeError, IndexError) as error:
            self.send(f"{tag} BAD {error}")

    def report_changes(self) -> None:
        if self.folder is None:
            return
        uids = [m.uid for m in self.folder.messages]
        for index in range(len(self.known), 0, -1):
            if self.known[index - 1] not in uids:
                self.send(f"* {index} EXPUNGE")
                del self.known[index - 1]
        if len(uids) > len(self.known):
            self.known = uids
            self.send(f"* {len(uids)} EXISTS")

    # #pragma mark - commands

    def capabilities(self) -> str:
        names = ["IMAP4rev1", "IDLE", "ID"]
        if not self.options.no_move:
            names.append("MOVE")
        if not self.options.no_uidplus:
            names.append("UIDPLUS")
        if not self.options.no_special_use:
            names.append("SPECIAL-USE")
        return "CAPABILITY " + " ".join(names)

    def do_capability(self) -> None:
        self.send("* " + self.capabilities())

    def do_login(self, _user, _password) -> str:
        return f"[{self.capabilities()}] Logged in"

    def do_id(self, _arguments) -> None:
        self.send('* ID ("name" "R5 IMAP test server")')

    def do_noop(self) -> None:
        pass

    def do_logout(self) -> None:
        self.send("* BYE")

    def do_list(self, _reference, _pattern, *_options) -> None:
        for folder in self.store.folders.values():
            attribute = folder.attribute
            if self.options.no_special_use:
                attribute = ""
            self.send(f'* LIST ({attribute}) "/" {quote(folder.name)}')

    def do_lsub(self, _reference, _pattern) -> None:
        for name in self.store.folders:
            if name not in self.options.unsubscribed:
                self.send(f'* LSUB () "/" {quote(name)}')

    def do_subscribe(self, _name) -> None:
        pass

    def do_unsubscribe(self, _name) -> None:
        pass

    def named(self, name: str) -> Folder:
        folder = self.store.get(name)
        if folder is None:
            raise No("[TRYCREATE] No such folder")
        return folder

    def do_create(self, name: str) -> None:
        if self.store.get(name) is not None:
            raise No("[ALREADYEXISTS] The folder exists")
        self.store.create(name)

    def do_select(self, name: str) -> str:
        self.folder = None
        folder = self.named(name)
        self.known = [m.uid for m in folder.messages]
        self.send("* FLAGS (\\Seen \\Answered \\Flagged \\Deleted \\Draft)")
        self.send(f"* {len(folder.messages)} EXISTS")
        self.send("* 0 RECENT")
        self.send(f"* OK [UIDVALIDITY {folder.validity}] UIDs valid")
        self.send(f"* OK [UIDNEXT {folder.next_uid}] Next UID")
        self.folder = folder
        return "[READ-WRITE] Selected"

    def selected(self) -> Folder:
        if self.folder is None:
            raise Bad("no folder selected")
        return self.folder

    def chosen(self, text: str, by_uid: bool = True) -> list[Message]:
        folder = self.selected()
        if by_uid:
            highest = folder.messages[-1].uid if folder.messages else 0
            ranges = parse_set(text, highest)
            return [m for m in folder.messages
                if any(a <= m.uid <= b for a, b in ranges)]
        ranges = parse_set(text, len(self.known))
        return [m for m in folder.messages if m.uid in self.known
            and any(a <= self.known.index(m.uid) + 1 <= b for a, b in ranges)]

    def do_fetch(self, text: str, items) -> None:
        self.fetch(self.chosen(text, False), items)

    def uid_fetch(self, text: str, items) -> None:
        self.fetch(self.chosen(text), items)

    def fetch(self, messages: list[Message], items) -> None:
        items = [str(i).upper() for i in
            (items if isinstance(items, list) else [items])]
        for message in messages:
            parts = [f"UID {message.uid}"]
            literal = None
            for item in items:
                if item == "FLAGS":
                    parts.append(f"FLAGS ({' '.join(sorted(message.flags))})")
                elif item == "RFC822.SIZE":
                    parts.append(f"RFC822.SIZE {len(message.data)}")
                elif item == "RFC822.HEADER":
                    literal = (item, message.header())
                elif item == "BODY.PEEK[TEXT]":
                    literal = ("BODY[TEXT]", message.text())
                elif item == "BODY.PEEK[]":
                    literal = ("BODY[]", message.data)
                elif item != "UID":
                    raise Bad(f"unknown item {item}")
            if literal is not None and literal[0] == "RFC822.HEADER":
                self.drop_when_asked()
            line = (f"* {self.known.index(message.uid) + 1} FETCH "
                f"({' '.join(parts)}")
            if literal is None:
                self.send(line + ")")
                continue
            if message.uid in self.options.leave_out:
                log(f"{self.name} LEFT OUT {message.uid}")
                continue
            self.send(f"{line} {literal[0]}", literal[1], ")")
            if self.options.extra_flags:
                # Another client changed the flags of the oldest message.
                self.send("* 1 FETCH (FLAGS (\\Seen))")
                self.send(f"* 1 FETCH (UID {self.known[0]} FLAGS (\\Seen))")

    def drop_when_asked(self) -> None:
        """--drop-after-headers: the connection is lost, once."""
        limit = self.options.drop_after_headers
        if limit and not self.store.dropped \
                and self.store.headers_sent >= limit:
            self.store.dropped = True
            log(f"{self.name} DROPPED after {limit} headers")
            raise Quit
        self.store.headers_sent += 1

    def uid_store(self, text: str, action: str, flags) -> None:
        flags = set(flags if isinstance(flags, list) else [flags])
        action = action.upper()
        for message in self.chosen(text):
            if action.startswith("+"):
                message.flags |= flags
            elif action.startswith("-"):
                message.flags -= flags
            else:
                message.flags = set(flags)
            if not action.endswith(".SILENT"):
                self.send(f"* {self.known.index(message.uid) + 1} FETCH "
                    f"(UID {message.uid} FLAGS "
                    f"({' '.join(sorted(message.flags))}))")

    def copy(self, text: str, name: str) -> tuple[list[Message], str]:
        target = self.named(name)
        if self.options.refuse_move:
            raise No("[NOPERM] Refused (--refuse-move)")
        messages = self.chosen(text)
        uids = [target.add(m.data, m.flags) for m in messages]
        if self.options.no_uidplus or not messages:
            return messages, ""
        return messages, (f"[COPYUID {target.validity} "
            f"{uid_list([m.uid for m in messages])} {uid_list(uids)}] ")

    def uid_copy(self, text: str, name: str) -> str:
        return self.copy(text, name)[1] + "Copied"

    def uid_move(self, text: str, name: str) -> str:
        if self.options.no_move:
            raise Bad("unknown command")
        messages, code = self.copy(text, name)
        self.send(f"* OK {code}Moved")
        folder = self.selected()
        folder.messages = [m for m in folder.messages if m not in messages]
        return "Moved"

    def uid_expunge(self, text: str) -> None:
        if self.options.no_uidplus:
            raise Bad("unknown command")
        gone = [m for m in self.chosen(text) if "\\Deleted" in m.flags]
        folder = self.selected()
        folder.messages = [m for m in folder.messages if m not in gone]

    def do_expunge(self) -> None:
        # The add-on must never send this: it takes everyone's messages.
        log(f"{self.name} WARNING: a plain EXPUNGE")
        folder = self.selected()
        folder.messages = [m for m in folder.messages
            if "\\Deleted" not in m.flags]

    def uid_search(self, *arguments) -> None:
        messages = list(self.selected().messages)
        keys = [str(a) for a in arguments]
        while keys:
            key = keys.pop(0).upper()
            if key == "ALL":
                continue
            if key == "UID":
                wanted = self.chosen(keys.pop(0))
            elif key == "HEADER":
                name, value = keys.pop(0), keys.pop(0).lower()
                wanted = [m for m in messages if value
                    in m.field(name).lower()]
            elif key in ("DELETED", "UNDELETED"):
                wanted = [m for m in messages
                    if ("\\Deleted" in m.flags) == (key == "DELETED")]
            else:
                raise Bad(f"unknown search key {key}")
            messages = [m for m in messages if m in wanted]
        self.send("* SEARCH" + "".join(f" {m.uid}" for m in messages))

    def do_append(self, name: str, *arguments) -> str:
        folder = self.named(name)
        data = arguments[-1]
        if not isinstance(data, bytes):
            raise Bad("no literal")
        if b"\r\n\r\n" not in data or re.search(rb"(?<!\r)\n", data):
            raise No("Not a message with CRLF line ends")
        flags = next((a for a in arguments if isinstance(a, list)), [])
        uid = folder.add(data, set(flags))
        if self.options.no_uidplus:
            return "Appended"
        return f"[APPENDUID {folder.validity} {uid}] Appended"

    def do_idle(self) -> None:
        self.selected()

    def idle(self) -> None:
        self.send("+ idling")
        while True:
            readable, _, _ = select.select([self.sock], [], [], 0.3)
            if readable:
                line = self.reader.readline(1024)
                if not line:
                    raise Quit
                log(f"{self.name} C: {line.decode().strip()}")
                return
            with self.store.lock:
                self.report_changes()


# #pragma mark - console


def console(store: Store) -> None:
    for line in sys.stdin:
        words = line.split()
        if not words:
            continue
        with store.lock:
            try:
                if words[0] == "quit":
                    raise SystemExit
                if words[0] == "add":
                    store.arrived += 1
                    store.folders[words[1]].add(make_message(store.arrived),
                        set())
                elif words[0] == "delete":
                    folder = store.folders[words[1]]
                    folder.messages = [m for m in folder.messages
                        if words[2] not in ("all", str(m.uid))]
                elif words[0] == "move":
                    folder = store.folders[words[1]]
                    message = folder.find(int(words[2]))
                    store.folders[words[3]].add(message.data, message.flags)
                    folder.messages.remove(message)
                elif words[0] == "renew":
                    folder = store.folders[words[1]]
                    folder.renew()
                elif words[0] != "show":
                    raise ValueError("unknown command")
            except (KeyError, IndexError, ValueError, AttributeError) as error:
                print(f"? {line.strip()}: {error!r}", flush=True)
            log(store.state())


def listen(options: argparse.Namespace, store: Store) -> socket.socket:
    server = socket.create_server((options.address, options.port))

    def accept() -> None:
        number = 0
        while True:
            try:
                sock, _ = server.accept()
            except OSError:
                return
            number += 1
            threading.Thread(target=Connection(sock, store, number).run,
                daemon=True).start()

    threading.Thread(target=accept, daemon=True).start()
    return server


# #pragma mark - self test


class Client:
    """Sends what imap_lib sends."""

    def __init__(self, port: int) -> None:
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=10)
        self.reader = self.sock.makefile("rb")
        self.count = 0
        assert self.reader.readline().startswith(b"* OK")

    def command(self, text: str, literal: bytes | None = None) -> str:
        self.count += 1
        tag = f"A{self.count:07}"
        self.sock.sendall(f"{tag} {text}\r\n".encode())
        if literal is not None:
            assert self.reader.readline().startswith(b"+")
            self.sock.sendall(literal + b"\r\n")
        answer = b""
        while True:
            line = self.reader.readline()
            if not line:
                raise ConnectionError(answer.decode())
            answer += line
            if line.startswith(tag.encode()):
                return answer.decode()


def self_test(arguments: list[str]) -> int:
    failures = 0

    def check(name: str, passed: bool, answer: str = "") -> None:
        nonlocal failures
        print(("ok   " if passed else "FAIL ") + name
            + ("" if passed else f": {answer!r}"))
        failures += not passed

    def start(*extra: str) -> tuple[Store, Client, socket.socket]:
        options = parse(["--port", "0", *extra])
        store = Store(options)
        server = listen(options, store)
        client = Client(server.getsockname()[1])
        client.command('LOGIN "tester" "x"')
        return store, client, server

    global log
    normal_log, log = log, lambda text: None

    store, client, server = start()
    answer = client.command("CAPABILITY")
    check("capabilities", "MOVE UIDPLUS SPECIAL-USE" in answer, answer)
    answer = client.command('LIST "" "*" RETURN (SPECIAL-USE)')
    check("special use", '(\\Trash) "/" "Trash"' in answer, answer)
    answer = client.command('SELECT "INBOX"')
    check("select", "* 5 EXISTS" in answer and "UIDVALIDITY 1000" in answer,
        answer)
    answer = client.command("FETCH 1:5 (FLAGS RFC822.SIZE UID)")
    check("entries", answer.count(" FETCH ") == 5, answer)
    answer = client.command("UID FETCH 1:2 (UID FLAGS RFC822.HEADER)")
    check("header", "Subject: Test message 2" in answer
        and "text of message" not in answer, answer)
    answer = client.command("UID FETCH 1 (UID BODY.PEEK[TEXT])")
    check("body", "text of message 1" in answer and "Subject" not in answer,
        answer)
    answer = client.command('UID MOVE 2 "Archive"')
    check("move", "* OK [COPYUID 1000 2 10001] Moved" in answer
        and "* 2 EXPUNGE" in answer, answer)
    answer = client.command('UID COPY 4:5 "Archive"')
    check("copy", "OK [COPYUID 1000 4:5 10002:10003]" in answer, answer)
    client.command("UID STORE 5 +FLAGS.SILENT (\\Deleted)")
    answer = client.command("UID EXPUNGE 4:5")
    # Only 5 is marked deleted; 4 stays.
    check("uid expunge", answer.count("EXPUNGE") == 1
        and "* 4 EXPUNGE" in answer, answer)
    answer = client.command('UID MOVE 2 "Archive"')
    check("move of nothing", " OK " in answer and "COPYUID" not in answer,
        answer)
    client.command('SELECT "Archive"')
    answer = client.command(
        'UID SEARCH HEADER "Message-ID" "<message-2@example.com>"')
    check("search, folded header", "* SEARCH 10001\r\n" in answer, answer)
    answer = client.command(
        'UID SEARCH HEADER "Message-ID" "<nobody@example.com>"')
    check("search, nothing", "* SEARCH\r\n" in answer, answer)
    data = make_message(9)
    answer = client.command(f'APPEND "INBOX" (\\Seen) {{{len(data)}}}', data)
    check("append", "OK [APPENDUID 1000 6]" in answer
        and store.folders["INBOX"].find(6).data == data, answer)
    answer = client.command('SELECT "Nowhere"')
    check("no such folder", " NO " in answer, answer)
    server.close()

    store, client, server = start("--no-move", "--no-uidplus")
    client.command('SELECT "INBOX"')
    check("no MOVE", " BAD " in client.command('UID MOVE 2 "Archive"'))
    answer = client.command('UID COPY 2 "Archive"')
    check("no COPYUID", " OK Copied" in answer, answer)
    check("no UID EXPUNGE", " BAD " in client.command("UID EXPUNGE 2"))
    server.close()

    store, client, server = start("--extra-flags", "--leave-out", "3")
    client.command('SELECT "INBOX"')
    answer = client.command("UID FETCH 2:3 (UID FLAGS RFC822.HEADER)")
    check("extra flags", "* 1 FETCH (UID 1 FLAGS (\\Seen))" in answer
        and "Test message 2" in answer, answer)
    check("left out", "Test message 3" not in answer, answer)
    server.close()

    store, client, server = start("--messages", "30",
        "--drop-after-headers", "10")
    client.command('SELECT "INBOX"')
    try:
        client.command("UID FETCH 1:30 (UID FLAGS RFC822.HEADER)")
        check("drop", False, "the connection was kept")
    except ConnectionError as error:
        check("drop", str(error).count("FETCH") == 10, str(error))
    server.close()

    store, client, server = start("--slow-check", "0.3", "--refuse-move")
    client.command('SELECT "INBOX"')
    before = time.monotonic()
    client.command("FETCH 1:5 (FLAGS RFC822.SIZE UID)")
    check("slow check", time.monotonic() - before >= 0.3)
    check("refused move", " NO " in client.command('UID MOVE 2 "Archive"'))
    with store.lock:
        store.folders["INBOX"].renew()
    answer = client.command('SELECT "INBOX"')
    check("renewed", "UIDVALIDITY 6000" in answer, answer)
    answer = client.command("UID FETCH 5 (UID RFC822.HEADER)")
    check("old UID, other message", "Test message 1\r\n" in answer, answer)
    server.close()

    log = normal_log
    print("FAILED" if failures else "all ok")
    return 1 if failures else 0


# #pragma mark -


def parse(arguments: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=1143)
    parser.add_argument("--address", default="127.0.0.1",
        help="the address to listen on (default: this computer only)")
    parser.add_argument("--messages", type=int, default=5,
        help="messages in the Inbox at the start (default: 5)")
    parser.add_argument("--no-move", action="store_true")
    parser.add_argument("--no-uidplus", action="store_true")
    parser.add_argument("--no-special-use", action="store_true")
    parser.add_argument("--different-uidvalidity", action="store_true")
    parser.add_argument("--refuse-move", action="store_true",
        help="answer NO to a move and a copy")
    parser.add_argument("--slow-check", type=float, default=0,
        metavar="SECONDS", help="wait before each part of a check is answered")
    parser.add_argument("--unsubscribed", action="append", default=[],
        metavar="FOLDER", help="a folder the account does not show")
    parser.add_argument("--drop-after-headers", type=int, default=0,
        metavar="N", help="lose the connection once, after N headers")
    parser.add_argument("--extra-flags", action="store_true",
        help="send flags nobody asked for after each header and text")
    parser.add_argument("--leave-out", action="append", default=[], type=int,
        metavar="UID", help="list this message, but never send it")
    parser.add_argument("--self-test", action="store_true")
    return parser.parse_args(arguments)


def main() -> int:
    options = parse(sys.argv[1:])
    if options.self_test:
        return self_test(sys.argv[1:])
    store = Store(options)
    server = listen(options, store)
    log(f"listening on {options.address}:{options.port}")
    log(store.state())
    try:
        console(store)
        # Standard input is closed (a background job): keep serving.
        while True:
            time.sleep(3600)
    except (KeyboardInterrupt, SystemExit):
        server.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
