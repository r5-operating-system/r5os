#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""A small NFSv4.0 server for testing the nfs4 file system of R5.

It keeps its files in memory, speaks TCP only, and can be told to refuse a
request with a chosen error, to restart, or to ask for a delegation back. That
is hard to get from a real server at the right moment. It is not meant to keep
anybody's files: everything is gone at the end, and without --check-users there
are no permissions.

    python3 scripts/nfs-test-server.py --port 2049

In R5, with this computer at 10.0.2.2 (QEMU's own network):

    mount -t nfs4 -p "10.0.2.2:/ port=2049 proto=tcp" /nfs

Commands, one a line, on the standard input:

    error READ EXPIRED 1     refuse the next READ with NFS4ERR_EXPIRED
    error OPEN GRACE 3       the next three; without a number until "clear"
    clear                    refuse nothing any more
    restart [seconds]        forget all clients, open files and data that was
                             not committed, and take only reclaims during the
                             grace period (5 seconds)
    recall                   ask for all delegations back
    state                    show the open files, locks and delegations
    put NAME TEXT            write a file in the top folder from this side
    owner NAME UID GID MODE  give a file in the top folder to a user and a group,
                             for --check-users: owner readme 0 100 640
    quit

With --delegations and QEMU's own network, R5 is reached for a recall through a
forwarded port. The server writes the address R5 gives, such as
10.0.2.15.192.3: the port is 192 * 256 + 3. Forward a port of this computer to
it, and start the server with --callback-host 127.0.0.1 --callback-port PORT.

With --check-users the server looks at the user, the group and the extra groups
in each request, at ACCESS, OPEN, READ and WRITE of a file, and refuses with
NFS4ERR_ACCESS what the mode of the file does not allow. The owner of a file can
always read and write what is open, as on other servers. User 0 is nobody,
unless --trust-root is given. Folders are not checked.

Every compound is written to the standard output with its result.
"""

import argparse
import os
import socket
import struct
import sys
import threading
import time

NFS_PROGRAM = 100003

OPS = {
    3: "ACCESS", 4: "CLOSE", 5: "COMMIT", 6: "CREATE", 8: "DELEGRETURN",
    9: "GETATTR", 10: "GETFH", 11: "LINK", 12: "LOCK", 13: "LOCKT",
    14: "LOCKU", 15: "LOOKUP", 16: "LOOKUPP", 17: "NVERIFY", 18: "OPEN",
    19: "OPENATTR", 20: "OPEN_CONFIRM", 22: "PUTFH", 24: "PUTROOTFH",
    25: "READ", 26: "READDIR", 27: "READLINK", 28: "REMOVE", 29: "RENAME",
    30: "RENEW", 32: "SAVEFH", 34: "SETATTR", 35: "SETCLIENTID",
    36: "SETCLIENTID_CONFIRM", 37: "VERIFY", 38: "WRITE",
    39: "RELEASE_LOCKOWNER",
}

ERRORS = {
    "OK": 0, "PERM": 1, "NOENT": 2, "IO": 5, "NXIO": 6, "ACCESS": 13,
    "EXIST": 17, "NOTDIR": 20, "ISDIR": 21, "INVAL": 22, "FBIG": 27,
    "NOSPC": 28, "ROFS": 30, "NAMETOOLONG": 63, "NOTEMPTY": 66, "DQUOT": 69,
    "STALE": 70, "BADHANDLE": 10001, "NOTSUPP": 10004, "SERVERFAULT": 10006,
    "DELAY": 10008, "SAME": 10009, "DENIED": 10010, "EXPIRED": 10011,
    "LOCKED": 10012, "GRACE": 10013, "FHEXPIRED": 10014, "RESOURCE": 10018,
    "MOVED": 10019, "NOFILEHANDLE": 10020, "STALE_CLIENTID": 10022,
    "STALE_STATEID": 10023, "OLD_STATEID": 10024, "BAD_STATEID": 10025,
    "BAD_SEQID": 10026, "NOT_SAME": 10027, "LEASE_MOVED": 10031,
    "NO_GRACE": 10033, "RECLAIM_BAD": 10034, "BADXDR": 10036,
    "LOCKS_HELD": 10037, "OPENMODE": 10038, "OP_ILLEGAL": 10044,
    "ADMIN_REVOKED": 10047, "CB_PATH_DOWN": 10048,
}
ERROR_NAMES = {value: name for name, value in ERRORS.items()}

# After these the sequence number of the owner does not move (RFC 7530, 9.1.7).
KEEPS_SEQUENCE = {
    ERRORS[name] for name in (
        "STALE_CLIENTID", "STALE_STATEID", "BAD_STATEID", "BAD_SEQID",
        "BADXDR", "RESOURCE", "NOFILEHANDLE", "MOVED")
}

REG, DIR, LNK, ATTRDIR, NAMEDATTR = 1, 2, 5, 8, 9
FSID = (0x5235, 1)

# user, group and extra groups
NOBODY = (65534, 65534, [])


class NFSError(Exception):
    def __init__(self, name):
        super().__init__(name)
        self.code = ERRORS[name]


class Reader:
    def __init__(self, data):
        self.data = data
        self.position = 0

    def _take(self, size):
        end = self.position + size
        if end > len(self.data):
            raise NFSError("BADXDR")
        result = self.data[self.position:end]
        self.position = end
        return result

    def uint(self):
        return struct.unpack(">I", self._take(4))[0]

    def hyper(self):
        return struct.unpack(">Q", self._take(8))[0]

    def opaque(self):
        size = self.uint()
        result = self._take(size)
        self._take(-size % 4)
        return result

    def stateid(self):
        return self.uint(), self._take(12)

    def bitmap(self):
        words = [self.uint() for _ in range(self.uint())]
        return [word * 32 + bit for word, value in enumerate(words)
                for bit in range(32) if value & (1 << bit)]


def uint(value):
    return struct.pack(">I", value & 0xFFFFFFFF)


def hyper(value):
    return struct.pack(">Q", value & 0xFFFFFFFFFFFFFFFF)


def opaque(data):
    return uint(len(data)) + data + bytes(-len(data) % 4)


def bitmap(numbers):
    words = [0, 0]
    for number in numbers:
        words[number // 32] |= 1 << (number % 32)
    return uint(2) + uint(words[0]) + uint(words[1])


class Node:
    next_id = 2

    def __init__(self, kind, mode, parent=None):
        self.id = Node.next_id
        Node.next_id += 1
        self.kind = kind
        self.mode = mode & 0o7777
        self.parent = parent
        self.links = 1
        self.owner = b"nobody"
        self.group = b"nobody"
        # for --check-users
        self.uid = self.gid = 0
        self.data = bytearray()
        # what a restart leaves, when that is not the same as data
        self.stored = None
        self.entries = {}
        self.attributes = None
        self.created = self.accessed = self.modified = time.time()
        self.change = 1

    def touch(self):
        self.change += 1
        self.modified = time.time()

    def contents(self, stored):
        """The buffers that a change goes to."""
        if not stored and self.stored is None:
            self.stored = bytearray(self.data)
        if not stored or self.stored is None:
            return [self.data]
        return [self.data, self.stored]

    def resize(self, size):
        for data in self.contents(True):
            del data[size:]
            data += bytes(size - len(data))

    def write(self, offset, new, stored):
        for data in self.contents(stored):
            if offset > len(data):
                data += bytes(offset - len(data))
            data[offset:offset + len(new)] = new


class State:
    """An open file, the locks of one owner on it, or a delegation."""

    def __init__(self, kind, node, client, owner, access=0):
        self.kind = kind
        self.node = node
        self.client = client
        self.owner = owner
        self.access = access
        self.sequence = 1
        self.other = os.urandom(12)
        self.confirmed = True
        self.locks = []

    def stateid(self):
        return uint(self.sequence) + self.other


def open_mode(access):
    """The bits of a file mode for the access of an OPEN."""
    return (4 if access & 1 else 0) | (2 if access & 2 else 0)


def encode_time(value):
    return hyper(int(value)) + uint(int((value % 1) * 1000000000))


class Server:
    def __init__(self, options):
        self.options = options
        self.lock = threading.RLock()
        self.root = Node(DIR, 0o755)
        self.root.parent = self.root
        self.nodes = {self.root.id: self.root}
        self.injected = {}
        self.grace_end = 0
        self.write_verifier = os.urandom(8)
        self.forget_state()

        greeting = self.add(self.root, b"readme", Node(REG, 0o644))
        greeting.data += b"This file is kept in memory by nfs-test-server.py.\n"
        large = self.add(self.root, b"large", Node(REG, 0o644))
        large.data += bytes(i * 7 % 251 for i in range(3 * 1024 * 1024))
        self.add(self.root, b"folder", Node(DIR, 0o755))
        link = self.add(self.root, b"link", Node(LNK, 0o777))
        link.data += b"readme"

    def forget_data(self):
        self.write_verifier = os.urandom(8)
        for node in self.nodes.values():
            if node.stored is not None:
                print("file", node.id, "lost what was not committed")
                node.data = node.stored
                node.stored = None

    def forget_state(self):
        self.clients = {}
        self.pending = {}
        self.states = {}
        self.sequences = {}

    # -- files

    def add(self, folder, name, node):
        node.parent = folder
        folder.entries[name] = node
        self.nodes[node.id] = node
        folder.touch()
        return node

    def drop(self, folder, name):
        node = folder.entries.pop(name)
        node.links -= 1
        folder.touch()
        if node.links == 0 and not any(
                state.node is node for state in self.states.values()):
            self.nodes.pop(node.id, None)
        return node

    def handle(self, node):
        return opaque(struct.pack(">QQ", 0x5235544553540000, node.id))

    # -- attributes

    def supported(self):
        numbers = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 19, 20, 22, 23, 24,
                   30, 31, 33, 35, 36, 37, 43, 44, 47, 48, 50, 52, 53, 54}
        return numbers

    def attribute(self, node, number):
        count = len(self.nodes)
        size = len(node.data) if node.kind in (REG, LNK, NAMEDATTR) else 4096
        return {
            0: lambda: bitmap(self.supported()),
            1: lambda: uint(node.kind),
            2: lambda: uint(0),
            3: lambda: hyper(node.change),
            4: lambda: hyper(size),
            5: lambda: uint(1),
            6: lambda: uint(1),
            7: lambda: uint(node.attributes is not None),
            8: lambda: hyper(FSID[0]) + hyper(FSID[1]),
            9: lambda: uint(1),
            10: lambda: uint(self.options.lease),
            11: lambda: uint(0),
            19: lambda: self.handle(node),
            20: lambda: hyper(node.id),
            22: lambda: hyper(1000000 - count),
            23: lambda: hyper(1000000),
            24: lambda: uint(0) + uint(0),
            30: lambda: hyper(self.options.io_size),
            31: lambda: hyper(self.options.io_size),
            33: lambda: uint(node.mode),
            35: lambda: uint(node.links),
            36: lambda: opaque(node.owner),
            37: lambda: opaque(node.group),
            43: lambda: hyper(1 << 30),
            44: lambda: hyper(1 << 31),
            47: lambda: encode_time(node.accessed),
            50: lambda: encode_time(node.created),
            52: lambda: encode_time(node.modified),
            53: lambda: encode_time(node.modified),
        }[number]()

    def attributes(self, node, asked):
        numbers = sorted(set(asked) & self.supported() - {48, 54})
        values = b"".join(self.attribute(node, number) for number in numbers)
        return bitmap(numbers) + opaque(values)

    def set_attributes(self, node, reader):
        numbers = reader.bitmap()
        values = Reader(reader.opaque())
        for number in numbers:
            if number == 4:
                size = values.hyper()
                if size > 1 << 28:
                    raise NFSError("FBIG")
                node.resize(size)
            elif number == 33:
                node.mode = values.uint() & 0o7777
            elif number == 36:
                node.owner = values.opaque()
            elif number == 37:
                node.group = values.opaque()
            elif number in (48, 54):
                moment = time.time()
                if values.uint() == 1:
                    moment = values.hyper() + values.uint() / 1000000000
                if number == 48:
                    node.accessed = moment
                else:
                    node.modified = moment
            else:
                raise NFSError("INVAL")
        if numbers:
            node.change += 1
        return numbers

    def matches(self, node, reader):
        numbers = reader.bitmap()
        values = reader.opaque()
        return values == b"".join(
            self.attribute(node, number) for number in numbers)

    # -- open files, locks and delegations

    def find_state(self, stateid, *kinds):
        sequence, other = stateid
        state = self.states.get(other)
        if state is None:
            raise NFSError("STALE_STATEID" if self.grace_end else "BAD_STATEID")
        if kinds and state.kind not in kinds:
            raise NFSError("BAD_STATEID")
        if state.kind != "delegation" and sequence not in (0, state.sequence):
            raise NFSError(
                "OLD_STATEID" if sequence < state.sequence else "BAD_STATEID")
        return state

    def check_io(self, stateid, write):
        if stateid[1] in (bytes(12), b"\xff" * 12):
            return
        state = self.find_state(stateid)
        if write and not state.access & 2:
            raise NFSError("OPENMODE")

    def allowed(self, node, user):
        """The bits of the mode (4 to read, 2 to write) that the user has."""
        if not self.options.check_users or node.kind != REG:
            return 7
        uid, gid, groups = user
        if uid == 0:
            if self.options.trust_root:
                return 7
            uid, gid, groups = NOBODY
        if uid == node.uid:
            return node.mode >> 6 & 7
        if node.gid == gid or node.gid in groups:
            return node.mode >> 3 & 7
        return node.mode & 7

    def check_user(self, node, context, wanted, opened):
        user = context["user"]
        if opened and node.kind == REG and user[0] == node.uid != 0:
            return
        if self.allowed(node, user) & wanted != wanted:
            raise NFSError("ACCESS")

    def check_sequence(self, owner, sequence):
        last = self.sequences.get(owner)
        if last is not None and sequence != (last + 1) & 0xFFFFFFFF:
            print(f"  sequence {sequence} of an owner, expected {last + 1}")
            raise NFSError("BAD_SEQID")

    def conflict(self, node, kind, start, length, owner):
        end = start + length
        for state in self.states.values():
            if state.kind != "lock" or state.node is not node \
                    or state.owner == owner:
                continue
            for other_kind, other_start, other_length in state.locks:
                if (kind in (2, 4) or other_kind in (2, 4)) \
                        and start < other_start + other_length \
                        and other_start < end:
                    return (hyper(other_start) + hyper(other_length)
                            + uint(other_kind) + hyper(state.client)
                            + opaque(state.owner[2]))
        return None

    # -- requests

    def compound(self, reader, user):
        tag = reader.opaque()
        reader.uint()
        count = reader.uint()
        context = {"current": None, "saved": None, "user": user}
        results = []
        names = []
        code = 0
        for _ in range(count):
            number = reader.uint()
            name = OPS.get(number, "ILLEGAL")
            body = b""
            context["owner"] = None
            try:
                operation = getattr(self, "op_" + name.lower(), None)
                if operation is None:
                    raise NFSError("OP_ILLEGAL")
                refused = self.take_injected(name)
                if refused is not None:
                    self.count_refused(name, reader, context, refused)
                    raise NFSError(refused)
                body = operation(reader, context) or b""
                code = 0
            except NFSError as error:
                code = error.code
                body = getattr(error, "body", b"")
            if context["owner"] is not None and code not in KEEPS_SEQUENCE:
                owner, sequence = context["owner"]
                self.sequences[owner] = sequence
            results.append(uint(number if number in OPS else 10044)
                           + uint(code) + body)
            names.append(name if code == 0
                         else f"{name}={ERROR_NAMES.get(code, code)}")
            if code != 0:
                break
        if self.options.check_users:
            uid, gid, groups = user
            names.append(f"(user {uid}, group {gid}, extra groups "
                         f"{', '.join(map(str, groups)) or 'none'})")
        print(time.strftime("%H:%M:%S "), " ".join(names), flush=True)
        return uint(code) + opaque(tag) + uint(len(results)) + b"".join(results)

    def take_injected(self, name):
        entry = self.injected.get(name)
        if entry is None:
            return None
        if entry[1] is not None:
            entry[1] -= 1
            if entry[1] <= 0:
                del self.injected[name]
        return entry[0]

    def count_refused(self, name, reader, context, refused):
        """A refused request can still move the sequence of its owner on."""
        if name == "OPEN":
            sequence = reader.uint()
            reader.uint()
            reader.uint()
            owner = ("open", reader.hyper(), reader.opaque())
        elif name in ("CLOSE", "OPEN_CONFIRM"):
            if name == "CLOSE":
                sequence = reader.uint()
                state = self.states.get(reader.stateid()[1])
            else:
                state = self.states.get(reader.stateid()[1])
                sequence = reader.uint()
            if state is None:
                return
            owner = ("open", state.client, state.owner[2])
        elif name == "LOCKU":
            reader.uint()
            sequence = reader.uint()
            state = self.states.get(reader.stateid()[1])
            if state is None:
                return
            owner = ("lock", state.client, state.owner[2])
        elif name == "LOCK":
            for _ in range(2):
                reader.uint()
            reader.hyper()
            reader.hyper()
            if reader.uint():
                sequence = reader.uint()
                state = self.states.get(reader.stateid()[1])
                kind = "open"
            else:
                state = self.states.get(reader.stateid()[1])
                sequence = reader.uint()
                kind = "lock"
            if state is None:
                return
            owner = (kind, state.client, state.owner[2])
        else:
            return
        if refused != "BAD_SEQID":
            self.check_sequence(owner, sequence)
        context["owner"] = (owner, sequence)

    @staticmethod
    def current(context, *kinds):
        node = context["current"]
        if node is None:
            raise NFSError("NOFILEHANDLE")
        if kinds and node.kind not in kinds:
            if DIR in kinds:
                raise NFSError("NOTDIR")
            raise NFSError("ISDIR" if node.kind == DIR else "INVAL")
        return node

    def op_putrootfh(self, reader, context):
        context["current"] = self.root

    def op_putfh(self, reader, context):
        data = reader.opaque()
        if len(data) != 16:
            raise NFSError("BADHANDLE")
        node = self.nodes.get(struct.unpack(">QQ", data)[1])
        if node is None:
            raise NFSError("STALE")
        context["current"] = node

    def op_getfh(self, reader, context):
        return self.handle(self.current(context))

    def op_savefh(self, reader, context):
        context["saved"] = self.current(context)

    def op_lookup(self, reader, context):
        name = reader.opaque()
        folder = self.current(context, DIR, ATTRDIR)
        if name not in folder.entries:
            raise NFSError("NOENT")
        context["current"] = folder.entries[name]

    def op_lookupp(self, reader, context):
        folder = self.current(context, DIR)
        if folder is self.root:
            raise NFSError("NOENT")
        context["current"] = folder.parent

    def op_access(self, reader, context):
        node = self.current(context)
        asked = reader.uint()
        mode = self.allowed(node, context["user"])
        # LOOKUP and DELETE are about what is in a folder
        granted = ((0x12 if node.kind in (DIR, ATTRDIR) else 0)
                   | (0x01 if mode & 4 else 0) | (0x0C if mode & 2 else 0)
                   | (0x20 if mode & 1 else 0))
        return uint(asked) + uint(asked & granted)

    def op_getattr(self, reader, context):
        return self.attributes(self.current(context), reader.bitmap())

    def op_setattr(self, reader, context):
        stateid = reader.stateid()
        node = self.current(context)
        if stateid[1] not in (bytes(12), b"\xff" * 12):
            self.find_state(stateid)
        return bitmap(self.set_attributes(node, reader))

    def op_verify(self, reader, context):
        if not self.matches(self.current(context), reader):
            raise NFSError("NOT_SAME")

    def op_nverify(self, reader, context):
        if self.matches(self.current(context), reader):
            raise NFSError("SAME")

    def op_read(self, reader, context):
        stateid = reader.stateid()
        offset = reader.hyper()
        count = min(reader.uint(), self.options.io_size)
        node = self.current(context, REG, NAMEDATTR)
        self.check_io(stateid, False)
        self.check_user(node, context, 4, True)
        data = bytes(node.data[offset:offset + count])
        return uint(offset + len(data) >= len(node.data)) + opaque(data)

    def op_write(self, reader, context):
        stateid = reader.stateid()
        offset = reader.hyper()
        stable = reader.uint()
        data = reader.opaque()[:self.options.io_size]
        node = self.current(context, REG, NAMEDATTR)
        self.check_io(stateid, True)
        self.check_user(node, context, 2, True)
        if offset + len(data) > 1 << 28:
            raise NFSError("FBIG")
        node.write(offset, data, stable != 0)
        node.touch()
        return uint(len(data)) + uint(stable) + self.write_verifier

    def op_commit(self, reader, context):
        reader.hyper()
        reader.uint()
        self.current(context).stored = None
        return self.write_verifier

    def op_readlink(self, reader, context):
        return opaque(bytes(self.current(context, LNK).data))

    def op_readdir(self, reader, context):
        cookie = reader.hyper()
        reader.hyper()
        reader.uint()
        limit = min(reader.uint(), 8192)
        asked = reader.bitmap()
        folder = self.current(context, DIR, ATTRDIR)
        # the position in the list, after the three cookies that are reserved
        names = list(folder.entries)
        start = max(cookie - 2, 0)
        result = bytes(8)
        index = start
        while index < len(names):
            entry = (uint(1) + hyper(index + 3) + opaque(names[index])
                     + self.attributes(folder.entries[names[index]], asked))
            if len(result) + len(entry) > limit and index > start:
                break
            result += entry
            index += 1
        return result + uint(0) + uint(index == len(names))

    def change_info(self, before, node):
        return uint(1) + hyper(before) + hyper(node.change)

    def op_create(self, reader, context):
        kind = reader.uint()
        target = reader.opaque() if kind == LNK else b""
        name = reader.opaque()
        folder = self.current(context, DIR)
        if kind not in (DIR, LNK):
            raise NFSError("NOTSUPP")
        if name in folder.entries:
            raise NFSError("EXIST")
        node = Node(kind, 0o755)
        node.data += target
        numbers = self.set_attributes(node, reader)
        before = folder.change
        context["current"] = self.add(folder, name, node)
        return self.change_info(before, folder) + bitmap(numbers)

    def op_remove(self, reader, context):
        name = reader.opaque()
        folder = self.current(context, DIR, ATTRDIR)
        if name not in folder.entries:
            raise NFSError("NOENT")
        if folder.entries[name].entries:
            raise NFSError("NOTEMPTY")
        before = folder.change
        self.drop(folder, name)
        return self.change_info(before, folder)

    def op_rename(self, reader, context):
        old = reader.opaque()
        new = reader.opaque()
        source = context["saved"]
        target = self.current(context, DIR, ATTRDIR)
        if source is None:
            raise NFSError("NOFILEHANDLE")
        if old not in source.entries:
            raise NFSError("NOENT")
        source_before, target_before = source.change, target.change
        node = source.entries[old]
        if target.entries.get(new) is not node:
            if new in target.entries:
                if target.entries[new].entries:
                    raise NFSError("NOTEMPTY")
                self.drop(target, new)
            del source.entries[old]
            source.touch()
            self.add(target, new, node)
        return (self.change_info(source_before, source)
                + self.change_info(target_before, target))

    def op_link(self, reader, context):
        name = reader.opaque()
        folder = self.current(context, DIR)
        node = context["saved"]
        if node is None:
            raise NFSError("NOFILEHANDLE")
        if node.kind == DIR:
            raise NFSError("ISDIR")
        if name in folder.entries:
            raise NFSError("EXIST")
        before = folder.change
        self.add(folder, name, node)
        node.links += 1
        return self.change_info(before, folder)

    def op_openattr(self, reader, context):
        reader.uint()
        node = self.current(context)
        if node.attributes is None:
            node.attributes = Node(ATTRDIR, 0o755, node)
            self.nodes[node.attributes.id] = node.attributes
        context["current"] = node.attributes

    # -- the client

    def op_setclientid(self, reader, context):
        verifier = reader.hyper()
        name = reader.opaque()
        reader.uint()
        network = reader.opaque().decode("ascii", "replace")
        address = reader.opaque().decode("ascii", "replace")
        ident = reader.uint()
        client = struct.unpack(">Q", os.urandom(8))[0]
        confirm = os.urandom(8)
        self.pending[client] = (confirm, name, verifier,
                                (network, address, ident))
        print("  the client can be called back at", address or "no address")
        return hyper(client) + confirm

    def op_setclientid_confirm(self, reader, context):
        client = reader.hyper()
        confirm = hyper(reader.hyper())
        entry = self.pending.pop(client, None)
        if entry is None or entry[0] != confirm:
            raise NFSError("STALE_CLIENTID")
        for old, other in list(self.clients.items()):
            if other[1] == entry[1]:
                del self.clients[old]
                for key, state in list(self.states.items()):
                    if state.client == old:
                        del self.states[key]
        self.clients[client] = entry

    def check_client(self, client):
        if client not in self.clients:
            raise NFSError("STALE_CLIENTID")

    def op_renew(self, reader, context):
        self.check_client(reader.hyper())

    def op_open(self, reader, context):
        sequence = reader.uint()
        access = reader.uint()
        reader.uint()
        client = reader.hyper()
        name = reader.opaque()
        owner = ("open", client, name)
        self.check_client(client)
        self.check_sequence(owner, sequence)
        context["owner"] = (owner, sequence)

        create = reader.uint()
        how = 0
        if create:
            how = reader.uint()
            if how == 2:
                raise NFSError("NOTSUPP")
            attributes = Reader(bytes(reader.data))
            attributes.position = reader.position
            reader.bitmap()
            reader.opaque()

        claim = reader.uint()
        in_grace = time.time() < self.grace_end
        node = self.current(context)
        before = after = node.change
        numbers = []
        if claim == 1:
            reader.uint()
            if not in_grace:
                raise NFSError("NO_GRACE")
        elif claim == 0:
            file_name = reader.opaque()
            if in_grace:
                raise NFSError("GRACE")
            folder = self.current(context, DIR, ATTRDIR)
            node = folder.entries.get(file_name)
            if node is None:
                if not create:
                    raise NFSError("NOENT")
                kind = NAMEDATTR if folder.kind == ATTRDIR else REG
                node = Node(kind, 0o644)
                node.uid, node.gid = context["user"][:2]
                numbers = self.set_attributes(node, attributes)
                self.add(folder, file_name, node)
            elif create and how == 1:
                raise NFSError("EXIST")
            elif create:
                self.check_user(node, context, open_mode(access), False)
                # only the size counts for a file that exists
                wanted = attributes.bitmap()
                if 4 in wanted and Reader(attributes.opaque()).hyper() == 0:
                    node.resize(0)
                    node.touch()
                    numbers = [4]
            if node.kind == DIR:
                raise NFSError("ISDIR")
            if node.kind == LNK:
                raise NFSError("INVAL")
            if not create:
                self.check_user(node, context, open_mode(access), False)
            after = folder.change
        else:
            raise NFSError("NOTSUPP")

        state = next((state for state in self.states.values()
                      if state.kind == "open" and state.node is node
                      and state.owner == owner), None)
        if state is None:
            state = State("open", node, client, owner, access)
            self.states[state.other] = state
        else:
            state.access |= access
            state.sequence += 1
        confirm = owner not in self.sequences
        state.confirmed = not confirm

        context["current"] = node
        flags = 4 | (2 if confirm else 0)
        result = (state.stateid() + uint(1) + hyper(before) + hyper(after)
                  + uint(flags) + bitmap(numbers))
        return result + self.delegate(node, client, owner, access, confirm)

    def delegate(self, node, client, owner, access, confirm):
        if not self.options.delegations or confirm or any(
                state.node is node and (
                    state.kind == "delegation" or state.owner != owner)
                for state in self.states.values()):
            return uint(0)
        state = State("delegation", node, client, owner, 3)
        self.states[state.other] = state
        nobody = uint(0) + uint(0) + uint(0) + opaque(b"")
        if access & 2:
            return (uint(2) + state.stateid() + uint(0) + uint(1)
                    + hyper(1 << 30) + nobody)
        return uint(1) + state.stateid() + uint(0) + nobody

    def op_open_confirm(self, reader, context):
        state = self.find_state(reader.stateid(), "open")
        sequence = reader.uint()
        self.check_sequence(state.owner, sequence)
        context["owner"] = (state.owner, sequence)
        state.confirmed = True
        state.sequence += 1
        return state.stateid()

    def op_close(self, reader, context):
        sequence = reader.uint()
        state = self.find_state(reader.stateid(), "open")
        self.check_sequence(state.owner, sequence)
        context["owner"] = (state.owner, sequence)
        if any(other.kind == "lock" and other.node is state.node
               and other.client == state.client and other.locks
               for other in self.states.values()):
            raise NFSError("LOCKS_HELD")
        del self.states[state.other]
        state.sequence += 1
        return state.stateid()

    def op_delegreturn(self, reader, context):
        state = self.find_state(reader.stateid(), "delegation")
        del self.states[state.other]

    def op_lock(self, reader, context):
        kind = reader.uint()
        reclaim = reader.uint()
        start = reader.hyper()
        length = reader.hyper()
        node = self.current(context, REG)
        in_grace = time.time() < self.grace_end
        if reader.uint():
            sequence = reader.uint()
            opened = self.find_state(reader.stateid(), "open")
            self.check_sequence(opened.owner, sequence)
            context["owner"] = (opened.owner, sequence)
            lock_sequence = reader.uint()
            client = reader.hyper()
            owner = ("lock", client, reader.opaque())
            state = State("lock", node, client, owner, opened.access)
            state.sequence = 0
        else:
            state = self.find_state(reader.stateid(), "lock")
            lock_sequence = reader.uint()
            self.check_sequence(state.owner, lock_sequence)
            context["owner"] = (state.owner, lock_sequence)
        if in_grace != bool(reclaim):
            raise NFSError("GRACE" if in_grace else "NO_GRACE")
        denied = self.conflict(node, kind, start, length, state.owner)
        if denied is not None:
            error = NFSError("DENIED")
            error.body = denied
            raise error
        self.sequences[state.owner] = lock_sequence
        state.sequence += 1
        state.locks.append((kind, start, length))
        self.states[state.other] = state
        return state.stateid()

    def op_lockt(self, reader, context):
        kind = reader.uint()
        start = reader.hyper()
        length = reader.hyper()
        owner = ("lock", reader.hyper(), reader.opaque())
        denied = self.conflict(self.current(context, REG), kind, start, length,
                               owner)
        if denied is not None:
            error = NFSError("DENIED")
            error.body = denied
            raise error

    def op_locku(self, reader, context):
        reader.uint()
        sequence = reader.uint()
        state = self.find_state(reader.stateid(), "lock")
        self.check_sequence(state.owner, sequence)
        context["owner"] = (state.owner, sequence)
        start = reader.hyper()
        length = reader.hyper()
        state.locks = [lock for lock in state.locks
                       if (lock[1], lock[2]) != (start, length)]
        state.sequence += 1
        return state.stateid()

    def op_release_lockowner(self, reader, context):
        owner = ("lock", reader.hyper(), reader.opaque())
        for key, state in list(self.states.items()):
            if state.owner == owner:
                if state.locks:
                    raise NFSError("LOCKS_HELD")
                del self.states[key]
        self.sequences.pop(owner, None)

    # -- the network

    def serve(self, connection):
        try:
            while True:
                message = receive(connection)
                if message is None:
                    return
                send(connection, self.answer(message))
        except (OSError, NFSError) as error:
            print("connection closed:", error, flush=True)
        finally:
            connection.close()

    def answer(self, message):
        reader = Reader(message)
        xid = reader.uint()
        reader.uint()
        reader.uint()
        program = reader.uint()
        reader.uint()
        procedure = reader.uint()
        user = NOBODY
        flavor = reader.uint()
        credentials = Reader(reader.opaque())
        if flavor == 1:
            credentials.uint()
            credentials.opaque()
            user = (credentials.uint(), credentials.uint(),
                    [credentials.uint() for _ in range(credentials.uint())])
        reader.uint()
        reader.opaque()
        header = uint(xid) + uint(1) + uint(0) + uint(0) + opaque(b"")
        if program != NFS_PROGRAM:
            return header + uint(1)
        if procedure == 0:
            return header + uint(0)
        with self.lock:
            return header + uint(0) + self.compound(reader, user)

    def recall(self):
        with self.lock:
            delegations = [state for state in self.states.values()
                           if state.kind == "delegation"]
            calls = []
            for state in delegations:
                if state.client in self.clients:
                    calls.append((self.clients[state.client][3],
                                  uint(4) + state.stateid() + uint(0)
                                  + self.handle(state.node)))
        print(f"asking for {len(calls)} delegations back")
        for (network, address, ident), operation in calls:
            numbers = address.split(".")
            host = self.options.callback_host or ".".join(numbers[:4])
            port = self.options.callback_port \
                or int(numbers[4]) * 256 + int(numbers[5])
            call = (uint(1) + uint(0) + uint(2) + uint(0x40000000) + uint(1)
                    + uint(1) + uint(0) + opaque(b"") + uint(0) + opaque(b"")
                    + opaque(b"") + uint(0) + uint(ident) + uint(1)
                    + operation)
            try:
                with socket.create_connection((host, port), 5) as connection:
                    send(connection, call)
                    reply = receive(connection)
                print("answer:", "none" if reply is None else reply.hex())
            except OSError as error:
                print(f"no connection to {host}:{port}: {error}")

    def command(self, line):
        words = line.strip().split(None, 2)
        if not words:
            return True
        if words[0] == "quit":
            return False
        if words[0] == "recall":
            self.recall()
            return True
        with self.lock:
            if words[0] == "error" and len(words) == 3:
                name, _, count = words[2].partition(" ")
                operation = words[1].upper()
                if operation not in OPS.values() or name.upper() not in ERRORS:
                    print("unknown operation or error")
                    return True
                self.injected[operation] = [
                    name.upper(), int(count) if count.strip() else None]
            elif words[0] == "clear":
                self.injected.clear()
            elif words[0] == "restart":
                self.forget_state()
                self.forget_data()
                self.grace_end = time.time() + (
                    int(words[1]) if len(words) > 1 else 5)
            elif words[0] == "state":
                for state in self.states.values():
                    print(state.kind, "file", state.node.id, "sequence",
                          state.sequence, "access", state.access, state.locks)
            elif words[0] == "put" and len(words) == 3:
                name = words[1].encode()
                node = self.root.entries.get(name)
                if node is None:
                    node = self.add(self.root, name, Node(REG, 0o644))
                node.data[:] = words[2].encode() + b"\n"
                node.stored = None
                node.touch()
            elif words[0] == "owner" and len(words) == 3:
                node = self.root.entries.get(words[1].encode())
                try:
                    uid, gid, mode = words[2].split()
                    uid, gid, mode = int(uid), int(gid), int(mode, 8)
                except ValueError:
                    node = None
                if node is None:
                    print("no such file, or not UID GID MODE")
                    return True
                node.uid, node.gid, node.mode = uid, gid, mode & 0o7777
                node.change += 1
            else:
                print("unknown command")
                return True
        print("done", flush=True)
        return True


def receive(connection):
    message = b""
    while True:
        header = read_exactly(connection, 4)
        if header is None:
            return None
        size = struct.unpack(">I", header)[0]
        part = read_exactly(connection, size & 0x7FFFFFFF)
        if part is None:
            return None
        message += part
        if size & 0x80000000:
            return message


def read_exactly(connection, size):
    data = b""
    while len(data) < size:
        part = connection.recv(size - len(data))
        if not part:
            return None
        data += part
    return data


def send(connection, message):
    connection.sendall(uint(len(message) | 0x80000000) + message)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--listen", default="127.0.0.1",
                        help="address to listen on (default: this computer only)")
    parser.add_argument("--port", type=int, default=2049)
    parser.add_argument("--lease", type=int, default=30,
                        help="lease time in seconds (default 30)")
    parser.add_argument("--io-size", type=int, default=65536,
                        help="largest read and write in bytes (default 65536)")
    parser.add_argument("--delegations", action="store_true",
                        help="hand out delegations")
    parser.add_argument("--check-users", action="store_true",
                        help="check the user and the groups of each request")
    parser.add_argument("--trust-root", action="store_true",
                        help="with --check-users: user 0 can do everything")
    parser.add_argument("--callback-host",
                        help="where to reach R5 for a recall, when that is not "
                             "the address it gives (QEMU's own network)")
    parser.add_argument("--callback-port", type=int)
    options = parser.parse_args()

    server = Server(options)
    listener = socket.create_server((options.listen, options.port))
    print(f"listening on {options.listen}, port {options.port}", flush=True)

    def accept():
        while True:
            connection, address = listener.accept()
            print("connection from", address[0], flush=True)
            threading.Thread(target=server.serve, args=(connection,),
                             daemon=True).start()

    threading.Thread(target=accept, daemon=True).start()
    for line in sys.stdin:
        if not server.command(line):
            return
    # no commands (any more), keep serving
    threading.Event().wait()


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
