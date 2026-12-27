# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""An index that checkfs makes again from the files (#6197): one that programs
made, for an attribute. Nobody misses the files that are not in it, so checkfs
has to know by itself that it is not whole."""

from __future__ import annotations

import pathlib
import re
import shutil
import struct
import subprocess

INDICES = ("R5:data", "R5:more")
FILES = 120
# So many that the repair does not fit in the log at once
MANY_FILES = 3200
STOPS = 10
MAGIC = 0x69f6c2e8


class Volume:
    """A volume with two of these indices, and what its image holds."""

    def __init__(self, host, binary: pathlib.Path, work: pathlib.Path,
            env: dict, block_size: int, files: int = FILES):
        self.host = host
        self.binary = binary
        self.work = work
        self.env = env
        self.block_size = block_size
        self.files = files
        self.indices = INDICES if files == FILES else INDICES[:1]
        self.image = work / f"index-{files}.img"
        self.whole = work / f"whole-{block_size}-{files}.img"
        with open(self.image, "wb") as file:
            file.truncate(24 * 1024 * 1024)
        subprocess.run([str(binary), "--initialize", self.image.name,
            "R5 test", f"block_size {block_size}"], cwd=work, env=env,
            check=True, capture_output=True, timeout=host.BFS_TIMEOUT)
        commands = [(f"mkindex {index}", False)
            for index in (*INDICES, "R5:empty")]
        commands += [("mkdir /myfs/t", False),
            *((f"r5batch /myfs/t f {min(first + 200, files)} {first}", False)
                for first in range(0, files, 200)),
            ("r5write /myfs/own - o 0 5000 all 0", False)]
        for number in range(files):
            letter = chr(ord("a") + number % 26)
            if files == FILES:
                # (r5fail refuses only 8 bytes: of the two in turn)
                sizes = [8, 20 + number] if number % 2 == 0 \
                    else [20 + number, 8]
            else:
                sizes = [130 + number // 26]
            commands += [(f"r5write /myfs/t/f{number} {index} {letter} 0 "
                f"{size} all 0", False)
                for index, size in zip(self.indices, sizes)]
        self.problems, output = self.session("prepare", [*commands,
            ("sync", False), ("checkfs", False)])
        self.problems += host.checkfs_damage(output, 1)
        shutil.copy2(self.image, self.whole)
        self.data = self.whole.read_bytes()
        self.ag_shift = struct.unpack_from("<i", self.data, 512 + 76)[0]
        self.inodes = self.index_inodes()
        self.own = self.inode("own")

    def session(self, name: str, commands: list, **more) \
            -> tuple[list[str], str]:
        return self.host.fssh_session(self.binary, self.work,
            self.env | more.pop("env", {}), f"index-{self.block_size} {name}",
            [*commands, ("quit", False)], self.image.name, **more)

    def inode(self, name: str) -> int:
        """The place of the only node that is called \a name."""
        item = b"\x13\0\0\0" + name.encode() + b"\0"
        return next(at for at in range(0, len(self.data), self.block_size)
            if struct.unpack_from("<I", self.data, at)[0] == 0x3bbe0ad9
            and self.run_at(at + 4)[0] == at
            and item in self.data[at + 232:at + self.block_size])

    def index_inodes(self) -> dict[str, int]:
        """The entries of the folder of the indices, which fit in one node."""
        folder = self.run_at(512 + 124)[0]
        node = self.run_at(folder + 72)[0] + 1024
        count, length = struct.unpack_from("<HH", self.data, node + 24)
        keys = node + 28
        ends = keys + (28 + length + 7) // 8 * 8 - 28
        found = {}
        start = 0
        for number in range(count):
            end = struct.unpack_from("<H", self.data, ends + number * 2)[0]
            block = struct.unpack_from("<q", self.data,
                ends + count * 2 + number * 8)[0]
            found[self.data[keys + start:keys + end].decode()] \
                = block * self.block_size
            start = end
        return found

    def run_at(self, at: int) -> tuple[int, int]:
        """The place and the length of a block run, in bytes."""
        group, start, length = struct.unpack_from("<iHH", self.data, at)
        return (((group << self.ag_shift) + start) * self.block_size,
            length * self.block_size)

    def tree(self, index: str) -> int:
        at = self.run_at(self.inodes[index] + 72)[0]
        if struct.unpack_from("<I", self.data, at)[0] != MAGIC:
            raise RuntimeError(f"the header of {index} was not found")
        return at

    def restore(self) -> None:
        shutil.copy2(self.whole, self.image)

    def damage(self, at: int, contents: bytes) -> None:
        with open(self.image, "r+b") as file:
            file.seek(at)
            file.write(contents)

    def read(self, at: int, length: int) -> bytes:
        with open(self.image, "rb") as file:
            file.seek(at)
            return file.read(length)

    def missing(self, name: str) -> list[str]:
        """What is wrong after a repair: files that the searches do not find,
        or damage that checkfs still sees."""
        problems, output = self.session(f"{name}, after", [
            *((f"query {index}==*", False) for index in self.indices),
            ("checkfs", False)])
        found = len(re.findall(r"^  /myfs/t/f\d+$", output, re.MULTILINE))
        wanted = self.files * len(self.indices)
        if found != wanted:
            problems.append(f"{found} of {wanted} files found")
        if re.search(r"missing from index|invalid b\+tree", output):
            problems.append("there is still damage")
        return problems + self.host.checkfs_damage(output, 1)


def header(volume: Volume) -> list[str]:
    """What can be wrong in the first block of an index."""
    problems = []
    for what, at, contents in (
            ("no header", 0, bytes(1024)),
            ("a tree of 2 KB", 32, struct.pack("<q", 2048)),
            ("a tree of 1 TB", 32, struct.pack("<q", 1 << 40)),
            ("2^31 levels", 8, struct.pack("<I", 0x7fffffff)),
            ("no levels", 8, bytes(4)),
            ("nodes of 512 bytes", 4, struct.pack("<I", 512)),
            ("nodes of 512 bytes, R5:empty", 4, struct.pack("<I", 512)),
            ("a damaged root node", 1024, b"\x55" * 1024)):
        index = "R5:empty" if "empty" in what else "R5:data"
        volume.restore()
        volume.damage(volume.tree(index) + at, contents)
        more, output = volume.session(what, [("checkfs", False)])
        if not re.search(rf"^{index} \(.*invalid b\+tree", output,
                re.MULTILINE):
            more.append("checkfs did not see it")
        problems += [f"{what}: {p}" for p in more + volume.missing(what)]
    return problems


def stopped(volume: Volume) -> list[str]:
    """checkfs is stopped while it fills an index: the next one goes on."""
    problems = []
    tree = volume.tree("R5:data")
    for what, at, contents in (("no header", 0, bytes(1024)),
            ("damage further on", 3072, b"\x55" * 1024)):
        for nodes in (0, 30):
            for same in (True, False):
                name = f"{what}, stopped after {nodes}, {same}"
                volume.restore()
                volume.damage(tree + at, contents)
                again = [("checkfs", False)]
                more, output = volume.session(name, [
                    (f"r5stopcheck {nodes}", False), *(again if same else [])])
                if not same:
                    if struct.unpack("<I", volume.read(tree, 4))[0] == MAGIC:
                        more.append("the index looks whole")
                    later, output = volume.session(f"{name}, again", again)
                    more += later
                if "invalid b+tree" not in output:
                    more.append("the next run did not see it")
                problems += [f"{name}: {p}" for p in
                    more + volume.missing(name)]

    # A transaction cannot start: the first ones empty the index, and the last
    # one says that it is whole.
    used = 0
    for skip in (0, 1, 2, 60, *range(FILES, FILES + 9)):
        name = f"no transaction {skip}"
        volume.restore()
        volume.damage(tree, bytes(1024))
        statuses: dict = {}
        more, output = volume.session(name, [(f"r5fail start {skip}", False),
            ("checkfs", None), ("r5fail left", None)], statuses=statuses)
        if statuses["r5fail left"] == 0:
            used += 1
            if statuses["checkfs"] == 0:
                more.append("checkfs did not say so")
            if struct.unpack("<I", volume.read(tree, 4))[0] == MAGIC:
                more.append("the index looks whole")
            # What goes into the index now does not make it look whole either.
            later, output = volume.session(f"{name}, again", [
                ("r5write /myfs/new R5:data n 0 40 all 0", False),
                ("rm /myfs/new", False), ("checkfs", False)])
            more += later
            if "invalid b+tree" not in output:
                more.append("the next run did not see it")
        problems += [f"{name}: {p}" for p in more + volume.missing(name)]
    if not 4 < used < 13:
        problems.append(f"{used} transactions failed: the last was not tried")
    return problems


def power_cut(volume: Volume) -> list[str]:
    """The power goes at any write of the repair."""
    volume = Volume(volume.host, volume.binary, volume.work, volume.env,
        volume.block_size, MANY_FILES)
    problems = [*volume.problems]
    halfway = 0
    record = volume.work / "index-record.bin"
    for what, at in (("no header", 0), ("damage further on", 3072)):
        volume.restore()
        volume.damage(volume.tree("R5:data") + at, b"\x55" * 1024)
        before = volume.image.read_bytes()
        record.write_bytes(b"")
        more, _ = volume.session(f"{what}, record", [("checkfs", False)],
            env={"R5_WRITE_RECORD": str(record)})
        problems += more
        data = record.read_bytes()
        writes = []
        position = 0
        while position < len(data):
            pos, size = struct.unpack_from("<qq", data, position)
            position += 16
            if pos >= 0:
                writes.append((pos, data[position:position + size]))
                position += size
        for stop in sorted({round(i * len(writes) / STOPS)
                for i in range(STOPS + 1)}):
            disk = bytearray(before)
            for pos, contents in writes[:stop]:
                disk[pos:pos + len(contents)] = contents
            volume.image.write_bytes(disk)
            halfway += disk[volume.tree("R5:data"):][:4] == bytes(4)
            name = f"{what}, write {stop} of {len(writes)}"
            whole = what == "no header" and struct.unpack_from("<I", disk,
                volume.tree("R5:data"))[0] == MAGIC
            more, output = volume.session(name, [
                *([("query R5:data==*", False)] if whole else []),
                ("checkfs", False)])
            if whole and len(re.findall(r"^  /myfs/t/f\d+$", output,
                    re.MULTILINE)) != MANY_FILES:
                more.append("the index looks whole")
            problems += [f"{name}: {p}" for p in more + volume.missing(name)]
    record.unlink()
    if halfway < 4:
        problems.append(f"only {halfway} stops had a half-filled index")
    return problems


def one_of_two(volume: Volume) -> list[str]:
    """One index cannot be made again: the other one is."""
    problems = []
    for bad, good in (INDICES, INDICES[::-1]):
        # Its inode says that there is more of it than it has blocks for.
        name = f"{bad} is too long"
        volume.restore()
        for index in INDICES:
            volume.damage(volume.tree(index), bytes(1024))
        size = volume.inodes[bad] + 72 + 136
        volume.damage(size, struct.pack("<q",
            struct.unpack_from("<q", volume.data, size)[0] + (1 << 20)))
        statuses: dict = {}
        more, output = volume.session(name, [("checkfs", None),
            (f"query {good}==*", False)], statuses=statuses)
        if statuses["checkfs"] == 0 \
                or f'index "{bad}" is not repaired' not in output:
            more.append("checkfs did not say so")
        if len(re.findall(r"^  /myfs/t/f\d+$", output, re.MULTILINE)) != FILES:
            more.append(f"{good} is not whole")
        if volume.read(volume.tree(bad), 1024) != bytes(1024):
            more.append(f"{bad} was written")
        problems += [f"{name}: {p}" for p in more]

    # A file does not get into one of them.
    for skip in (50, 51):
        name = f"insert {skip} is refused"
        volume.restore()
        for index in INDICES:
            volume.damage(volume.tree(index), bytes(1024))
        statuses = {}
        more, output = volume.session(name, [(f"r5fail insert 1 {skip}", False),
            ("checkfs", None), ("r5fail left", False)], statuses=statuses)
        left = re.findall(r'index "(\S+)" is not repaired', output)
        if statuses["checkfs"] == 0 or len(left) != 1:
            more.append(f"checkfs left {left}")
        whole = [index for index in INDICES if struct.unpack("<I",
            volume.read(volume.tree(index), 4))[0] == MAGIC]
        if len(whole) != 1 or whole == left:
            more.append(f"{whole} look whole")
        later, _ = volume.session(f"{name}, again", [
            *((f"query {index}==*", False) for index in whole),
            ("checkfs", False)])
        problems += [f"{name}: {p}" for p in
            more + later + volume.missing(name)]
    return problems


def shared(volume: Volume) -> list[str]:
    """A file uses blocks of an index: they are not written over."""
    problems = []
    index = volume.inodes["R5:data"]
    tree = volume.tree("R5:data")
    own = volume.own
    place, length = volume.run_at(index + 72)
    run = volume.data[index + 72:index + 80]
    for what in ("no header", "damage further on", "only its indirect blocks"):
        volume.restore()
        if what == "only its indirect blocks":
            volume.damage(tree, bytes(1024))
            # They are the contents of the file: no more runs in there.
            file_run = volume.data[own + 72:own + 80]
            at, size = volume.run_at(own + 72)
            volume.damage(at, bytes(size))
            direct = volume.data[index + 72 + 96:index + 72 + 104]
            volume.damage(index + 72 + 104, file_run + direct)
        else:
            volume.damage(tree + (0 if what == "no header" else 3072),
                b"\x55" * 1024)
            volume.damage(own + 72, run)
            volume.damage(own + 72 + 96, struct.pack("<q", length))
            volume.damage(own + 72 + 136, struct.pack("<q", length))
        before = volume.read(place, length)
        statuses: dict = {}
        more, output = volume.session(what, [("checkfs", None)],
            statuses=statuses)
        if statuses["checkfs"] == 0 \
                or "something else uses its blocks" not in output:
            more.append("checkfs did not say that it left the index alone")
        if volume.read(place, length) != before:
            more.append("the blocks were written")
        problems += [f"{what}: {p}" for p in more]
    return problems


def other_type(volume: Volume) -> list[str]:
    """The tree of an index is fine, but its inode has another type."""
    problems = []
    for index, contents in (("name", b""), ("R5:data", b""),
            ("name", bytes(1024))):
        # (without its header, nobody would see that)
        volume.restore()
        mode = volume.inodes[index] + 20
        # a string (0100000000) becomes an int32
        volume.damage(mode, struct.pack("<I",
            struct.unpack_from("<I", volume.data, mode)[0] ^ 0o300000000))
        tree = volume.tree(index)
        volume.damage(tree, contents)
        before = volume.read(tree, 4096)
        more, _ = volume.session(f"type of {index}", [("checkfs", None)])
        if volume.read(tree, 4096) != before:
            more.append("the tree was written")
        problems += [f"type of {index}: {p}" for p in more]
    return problems


def kept_blocks(volume: Volume) -> list[str]:
    """Blocks in use that nothing leads to, while the name index is damaged: it
    may have known more, so they stay in use in that run."""
    problems = []
    blocks = len(volume.data) // volume.block_size
    bitmap = volume.block_size
    last = blocks // 8 - 2
    if volume.data[bitmap + last] != 0:
        raise RuntimeError("the end of the volume is in use")
    # A block of a file that is not in the bitmap makes that it is written.
    own = volume.run_at(volume.own + 72)[0] // volume.block_size
    for what, damage in (("name index", True), ("its inode", True),
            ("nothing else", False)):
        for unset in (False, True):
            volume.restore()
            if what == "its inode":
                volume.damage(volume.inodes["name"], bytes(volume.block_size))
            elif damage:
                volume.damage(volume.tree("name"), bytes(1024))
            volume.damage(bitmap + last, b"\xff")
            if unset:
                byte = volume.data[bitmap + own // 8]
                volume.damage(bitmap + own // 8,
                    bytes([byte & ~(1 << own % 8)]))
            more, output = volume.session(f"{what} {unset}", [
                ("checkfs", None)])
            if (volume.read(bitmap + last, 1) == b"\xff") != damage:
                more.append(f"the blocks were {'freed' if damage else 'kept'}")
            if damage != bool(re.search(
                    r"\d+ blocks that nothing uses stay in use", output)):
                more.append("checkfs says something else")
            later, _ = volume.session(f"{what} {unset}, again", [
                ("checkfs", False)])
            if volume.read(bitmap + last, 1) != b"\0":
                later.append("the next run did not free them")
            problems += [f"{what}, {unset}: {p}" for p in
                more + later + volume.missing(what)]
    return problems


def unread_value(volume: Volume) -> list[str]:
    """What a file has in an index cannot be read at that moment."""
    problems = []
    for skip in (0, 1, 50, FILES - 1):
        name = f"attribute {skip} is not read"
        volume.restore()
        for index in INDICES:
            volume.damage(volume.tree(index), bytes(1024))
        statuses: dict = {}
        more, output = volume.session(name, [(f"r5fail attribute {skip}", False),
            ("checkfs", None), ("r5fail left", False)], statuses=statuses)
        left = re.findall(r'index "(\S+)" is not repaired', output)
        whole = [index for index in INDICES if struct.unpack("<I",
            volume.read(volume.tree(index), 4))[0] == MAGIC]
        if statuses["checkfs"] == 0 or len(left) != 1 or len(whole) != 1 \
                or left == whole:
            more.append(f"checkfs left {left}, and {whole} look whole")
        later, _ = volume.session(f"{name}, again", [("checkfs", False)])
        more += later
        problems += [f"{name}: {p}" for p in more + volume.missing(name)]

    # Nothing is wrong with this volume, and checkfs does not say that it is.
    not_compared = 0
    for skip in (*range(0, 12), *range(100, 1100, 37)):
        name = f"name {skip} is not read"
        volume.restore()
        statuses = {}
        more, output = volume.session(name, [(f"r5fail name {skip}", False),
            ("checkfs", None), ("r5fail left", None),
            ("query name==f*", False)], statuses=statuses)
        if re.search("has another value|is missing from index", output):
            more.append("checkfs saw damage")
        if "is not compared with index" in output:
            not_compared += 1
            if statuses["checkfs"] == 0:
                more.append("checkfs did not say so")
        found = len(re.findall(r"^  /myfs/t/f\d+$", output, re.MULTILINE))
        if found != FILES:
            more.append(f"{found} names left")
        problems += [f"{name}: {p}" for p in more + volume.missing(name)]
    if not_compared == 0:
        problems.append("no file was left out of the comparison")
    return problems


def header_type(volume: Volume) -> list[str]:
    """Only the type in the first block of an index is wrong: the other repairs
    go on, and the type of the indices of BFS itself is known."""
    problems = []
    own = volume.run_at(volume.own + 72)[0] // volume.block_size
    at = volume.block_size + own // 8
    for index in ("name", "size", "last_modified", "R5:data"):
        volume.restore()
        tree = volume.tree(index)
        volume.damage(tree + 12, struct.pack("<I", 1))
        before = volume.read(tree, 4096)
        # a block that is not in the bitmap, and an index without its header
        volume.damage(at, bytes([volume.data[at] & ~(1 << own % 8)]))
        volume.damage(volume.tree("R5:more"), bytes(1024))
        statuses: dict = {}
        more, _ = volume.session(f"header of {index}", [("checkfs", None),
            ("query R5:more==*", False)], statuses=statuses)
        known = index != "R5:data"
        if (statuses["checkfs"] == 0) != known:
            more.append(f"checkfs ended with {statuses['checkfs']}")
        if volume.read(at, 1) != volume.data[at:at + 1]:
            more.append("the bitmap is not repaired")
        if struct.unpack("<I",
                volume.read(volume.tree("R5:more"), 4))[0] != MAGIC:
            more.append("R5:more is not repaired")
        if known:
            if volume.read(tree + 12, 4) != volume.data[tree + 12:tree + 16]:
                more.append("the type is not repaired")
            more += volume.missing(index)
        elif volume.read(tree, 4096) != before:
            more.append("the tree was written")
        problems += [f"header of {index}: {p}" for p in more]
    return problems


def folder_levels(volume: Volume) -> list[str]:
    """A folder says that it has too many levels: an index is still repaired."""
    problems = []
    for levels in (50000, 0xffffffff):
        volume.restore()
        volume.damage(volume.tree("R5:data"), bytes(1024))
        volume.damage(volume.run_at(volume.inode("t") + 72)[0] + 8,
            struct.pack("<I", levels))
        name = f"{levels} levels"
        more, _ = volume.session(name, [("checkfs", False)])
        problems += [f"{name}: {p}" for p in more + volume.missing(name)]
    return problems


def two_entries(volume: Volume) -> list[str]:
    """Two entries of a folder lead to one file: it is in the index once."""
    volume.restore()
    volume.damage(volume.tree("R5:data"), bytes(1024))
    folder, length = volume.run_at(volume.inode("t") + 72)
    first, second = (struct.pack("<q", volume.inode(name) // volume.block_size)
        for name in ("f0", "f1"))
    at = volume.data.index(second, folder, folder + length)
    volume.damage(at, first)
    # (the second file is gone, or checkfs keeps it and repairs nothing)
    volume.damage(volume.inode("f1"), bytes(volume.block_size))
    problems, output = volume.session("two entries", [("checkfs", None),
        ("query R5:data==*", False)])
    times = len(re.findall(r"^  /myfs/t/f[01]$", output, re.MULTILINE))
    if times != 1:
        problems.append(f"the file is found {times} times")
    return problems


TESTS = (("a damaged header", header), ("checkfs is stopped", stopped),
    ("a power cut in the repair", power_cut),
    ("one of two cannot be repaired", one_of_two),
    ("a file uses the same blocks", shared),
    ("a tree of another type", other_type),
    ("blocks that only the name index knows", kept_blocks),
    ("a value that cannot be read", unread_value),
    ("only its type is wrong", header_type),
    ("a folder with too many levels", folder_levels),
    ("two entries for one file", two_entries))


def run(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        result) -> None:
    work = work / "index"
    host.clean(work)
    work.mkdir()
    for block_size in (2048, 1024):
        volume = Volume(host, binary, work, env, block_size)
        for name, test in TESTS:
            name = f"an index made again, {name}, {block_size}"
            print(f"== bfs: {name}")
            problems = volume.problems + test(volume)
            if problems:
                print("   " + "\n   ".join(problems))
                result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
                    "look at CheckVisitor.cpp; the logs are in "
                    "generated/quality/bfs/run/index")
            else:
                result.passed.append(f"bfs: {name}")
