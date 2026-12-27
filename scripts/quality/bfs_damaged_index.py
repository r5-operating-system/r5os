# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Work goes on while an index is damaged (#6093): it is left alone, the syslog
says so once, and checkfs makes it again. An error that passes, like no memory,
takes the change back, and the index is kept."""

from __future__ import annotations

import itertools
import pathlib
import re
import struct
import time

import bfs_index

MAIN = ("name", "size", "last_modified")
NODE = 1024
DAMAGED = re.compile(r'The index "([^"]+)" of volume')
WRONG = re.compile(r"missing from index|name a node that is gone|"
    r"invalid b\+tree|was left alone")

# (command, how often the live queries hear of it)
CHANGES = (("touch /myfs/t/new", None), ("mkdir /myfs/t/dir", None),
    ("ln -s f0 /myfs/t/link", None), ("mv /myfs/t/f3 /myfs/t/g3", 0),
    # the name, size, date and both attributes of f5
    ("mv -f /myfs/t/f4 /myfs/t/f5", 5), ("r5size /myfs/t/f10 5000 all 0", 2),
    ("r5write /myfs/t/f7 R5:data z 0 8 all 0", 1),
    ("r5write /myfs/t/f7 R5:more z 0 3000 all 0", 1),
    ("r5rmattr /myfs/t/f8 R5:data", 1), ("r5rmattr /myfs/t/f9 R5:more", 1),
    # (nobody asks for it when there is no index and no live query)
    ("r5rmattr /myfs/t/f7 R5:more", None),
    ("r5write /myfs/t/f11 - n 0 3000 all 0", 2),
    ("rm -r /myfs/t/dir", None), ("rm -f /myfs/t/f6", 5))
LEFT = {f"f{i}" for i in range(bfs_index.FILES)} - {"f3", "f4", "f6"} \
    | {"g3", "new"}


class Volume(bfs_index.Volume):
    def __init__(self, *arguments):
        super().__init__(*arguments)
        self.find_nodes()

    def find_nodes(self) -> None:
        # where the nodes of each index are
        self.nodes = {}
        for index in (*MAIN, *self.indices):
            inode = self.inodes[index]
            size = struct.unpack_from("<q", self.data, inode + 72 + 136)[0]
            runs = (self.run_at(inode + 72 + 8 * i) for i in range(12))
            self.nodes[index] = [at + first for at, length in runs
                for first in range(0, length, NODE)][:size // NODE]

    def root(self, index: str) -> int:
        return struct.unpack_from("<q", self.data, self.tree(index) + 16)[0] \
            // NODE

    def leaves(self, index: str) -> list[int]:
        """The nodes with keys, from the first to the last."""
        node = self.root(index)
        while True:
            at = self.nodes[index][node]
            overflow = struct.unpack_from("<q", self.data, at + 16)[0]
            if overflow == -1:
                break
            count, length = struct.unpack_from("<HH", self.data, at + 24)
            values = at + (28 + length + 7) // 8 * 8 + 2 * count
            node = struct.unpack_from("<q", self.data, values)[0] // NODE
        found = []
        while True:
            at = self.nodes[index][node]
            found.append(at)
            right = struct.unpack_from("<q", self.data, at + 8)[0]
            if right == -1:
                return found
            node = right // NODE

    def contents(self, index: str) -> bytes:
        data = self.image.read_bytes()
        return b"".join(data[at:at + NODE] for at in self.nodes[index])

    def left_alone(self, index: str, before: bytes) -> bool:
        """Nothing changed but the magic number in its first block, which is
        gone: the next mount and checkfs know that files are missing. With a
        damaged root it cannot be opened, and a mount knows that by itself."""
        after = self.contents(index)
        root = self.root(index) * NODE
        if before[root + 24:root + 28] == b"\xff\x7f\xff\x7f":
            return after == before
        return after[:4] == bytes(4) and after[4:] == before[4:]

    def marked(self, index: str) -> bool:
        at = self.run_at(self.inodes[index] + 72)[0]
        return self.read(at, 4) == bytes(4)

    def break_index(self, index: str, how: str) -> None:
        if how == "header":
            self.damage(self.tree(index), bytes(NODE))
            return
        leaves = self.leaves(index)
        root = self.nodes[index][self.root(index)]
        which = {"leaves": leaves, "first leaf": leaves[:1],
            "last leaf": leaves[-1:]}[how]
        for at in which:
            if at != root:
                # (too many keys for a node)
                self.damage(at + 24, b"\xff\x7f\xff\x7f")
        if leaves == [root]:
            self.damage(root + 24, b"\xff\x7f\xff\x7f")

    def repaired(self, name: str, wanted: set[str] = LEFT,
            attributes: dict | None = None) -> list[str]:
        """checkfs made the index again, and it has every file."""
        problems, last = self.session(f"{name}, at last", [
            ("query name==*", False),
            *((f"query {index}==*", False) for index in attributes or {}),
            ("query size>=0", False), ("query last_modified>=0", False),
            ("checkfs", False)])
        found = re.findall(r"^  /myfs/t/(\S+)$", last, re.M)
        for file in sorted(wanted):
            times = 3 + sum(file not in without
                for without in (attributes or {}).values())
            if found.count(file) != times:
                problems.append(f"{file} was found {found.count(file)} of "
                    f"{times} times")
        extra = set(found) - wanted - {"link", "dir"}
        if extra:
            problems.append(f"found, too: {sorted(extra)[:5]}")
        if WRONG.search(last):
            problems.append("there is still damage")
        if DAMAGED.search(last):
            problems.append("an index is still left alone")
        return problems + self.host.checkfs_damage(last, 1)


ATTRIBUTES = {"R5:data": {"f8", "new"}, "R5:more": {"f7", "f9", "new"}}


def changes(volume: Volume) -> list[str]:
    """Everything that changes an index still works."""
    problems = []
    for index in (*MAIN, *volume.indices):
        for how in ("leaves", "last leaf", "header"):
            for same in (True, False):
                name = f"{index}, {how}, {'same' if same else 'later'}"
                volume.restore()
                volume.break_index(index, how)
                before = volume.contents(index)
                commands = []
                for command, told in CHANGES:
                    if told == 5 and index == "R5:more" and how == "leaves" \
                            and command.startswith("mv"):
                        # R5:data was removed, and all of it is done again
                        told = 6
                    commands.append((command, False))
                    # (the size comes when the contents are on the disk)
                    commands.append(("r5saver /myfs", False))
                    commands.append((f"r5fail told {told or 0}",
                        None if told is None else False))
                commands.append(("sync", False))
                same_tree: list[bool] = []
                commands.append((lambda: same_tree.append(
                    volume.left_alone(index, before)), None))
                check = [("checkfs", False)]
                more, output = volume.session(name,
                    commands + (check if same else []))
                damaged = DAMAGED.findall(output)
                # (not every change comes to the last leaf)
                if damaged != [index] and (how != "last leaf" or damaged):
                    more.append(f"the log says that {damaged} is damaged")
                if damaged and same_tree != [True] and how != "last leaf":
                    more.append("the damaged index was changed")
                if not same:
                    if how == "header" and output.count("corrupt!") != 1:
                        more.append("the index was opened again")
                    later, output = volume.session(f"{name}, checkfs", check)
                    more += later
                if "invalid b+tree" not in output:
                    more.append("checkfs did not see it")
                for other in re.findall(r'index "([^"]+)": \d+ entries', output):
                    if other != index:
                        more.append(f"{other} is not right, too")
                if re.search(r"[1-9]\d* blocks (?:could be freed|not alloc)",
                        output):
                    more.append("blocks are lost")
                more += volume.repaired(name, attributes=ATTRIBUTES)
                problems += [f"{name}: {p}" for p in more]
    return problems


# (index, change): the change is the one that finds the damage
FIRST = (("name", "touch /myfs/t/new"), ("name", "mkdir /myfs/t/dir"),
    ("name", "ln -s f0 /myfs/t/link"), ("name", "mv /myfs/t/f3 /myfs/t/g3"),
    ("size", "r5rename /myfs/t/f4 /myfs/t/f5 all 0"),
    ("name", "rm -f /myfs/t/f6"),
    ("name", "rm -r /myfs/t/old"), ("size", "r5size /myfs/t/f10 5000 all 0"),
    ("size", "r5write /myfs/t/f11 - n 20000 3000 all 0"),
    ("R5:data", "r5rmattr /myfs/t/f8 R5:data"),
    ("R5:data", "r5write /myfs/t/f7 R5:data z 0 8 all 0"),
    ("R5:more", "r5write /myfs/t/f7 R5:more z 0 3000 all 0"))


def first(volume: Volume) -> list[str]:
    """Every kind of change goes on when it finds the damage itself."""
    problems = []
    volume.restore()
    # (with different sizes the index of them has more than one leaf: one that
    # has only the root cannot be opened, and then there is nothing to repeat)
    more, _ = volume.session("first, prepare", [("mkdir /myfs/t/old", False),
        *((f"r5size /myfs/t/f{i} {10000 + i * 100} all 0", False)
            for i in range(volume.files)), ("sync", False)])
    problems += more
    contents = volume.image.read_bytes()
    volume.data = contents
    volume.find_nodes()
    if len(volume.leaves("size")) < 2:
        problems.append("size has one leaf: the test does not work")
    for index, command in FIRST:
        volume.image.write_bytes(contents)
        volume.break_index(index, "leaves")
        name = f"first, {command}"
        # (what is left for the sync is not told at once)
        told = [("r5saver /myfs", False),
            ("r5fail told 2", False)] if index == "size" \
            and "rename" not in command else []
        more, output = volume.session(name, [("r5fail told 0", None),
            (command, False), *told, ("sync", False),
            ("checkfs", False)])
        if DAMAGED.findall(output) != [index]:
            more.append(f"it did not find the damage in {index}")
        for other in re.findall(r'index "([^"]+)": \d+ entries', output):
            if other != index:
                more.append(f"{other} is not right, too")
        if re.search(r"[1-9]\d* blocks (?:could be freed|not alloc)", output):
            more.append("blocks are lost")
        later, output = volume.session(f"{name}, again", [("checkfs", False)])
        if WRONG.search(output):
            later.append("there is still damage")
        problems += [f"{name}: {p}" for p in more + later]
    volume.data = volume.whole.read_bytes()
    volume.find_nodes()
    return problems


def half(volume: Volume) -> list[str]:
    """The old key can go, and the leaf for the new one is damaged: the old one
    is there again, and stays."""
    problems = []
    volume.restore()
    volume.break_index("name", "last leaf")
    before = volume.contents("name")
    more, output = volume.session("half", [
        ("mv /myfs/t/f10 /myfs/t/zz", False), ("sync", False)])
    if not volume.left_alone("name", before):
        more.append("half of the change is in the index")
    if DAMAGED.findall(output) != ["name"]:
        more.append("the damage was not found")
    problems += more

    # A search that stops at the damage may not lose memory.
    later, output = volume.session("half, a search", [("query name==*", None),
        ("r5fail query name==*", False)])
    if "invalid node" not in output:
        later.append("the search did not come to the damage")
    problems += later

    # It is not kept up to date, but no search may give a wrong file.
    later, output = volume.session("half, queries", [
        ("mv /myfs/t/f11 /myfs/t/zy", False), ("query name==f10", None),
        ("query name==f11", None), ("query name==f12", False),
        ("checkfs", False), ("query name==f10", None), ("query name==zz", False),
        ("query name==zy", False)])
    found = re.findall(r"^  /myfs/t/(\S+)$", output, re.M)
    if found != ["f12", "zz", "zy"]:
        later.append(f"the queries found {found}")
    return problems + later + volume.repaired("half",
        LEFT - {"new", "g3", "f10", "f11"}
        | {"f3", "f4", "f6", "zz", "zy"})


def reused(volume: Volume) -> list[str]:
    """An index that is left alone has old sizes, dates and attributes: a search
    for them finds no file that has others by now."""
    problems = []
    # Different sizes, so that these indices have more than one leaf: the first
    # one, where the new size goes, is damaged. The new dates go to the last.
    volume.restore()
    more, _ = volume.session("old values, prepare", [
        *((f"r5size /myfs/t/f{i} {10000 + i * 100} all 0", False)
            for i in range(volume.files)), ("sync", False)])
    problems += more
    contents = volume.image.read_bytes()
    volume.data = contents
    volume.find_nodes()
    now = int(time.time()) + 1
    for index, how, query, change in (
            ("size", "first leaf", "size==15000", "r5size /myfs/t/f50 7 all 0"),
            ("last_modified", "last leaf", f"last_modified<={now}",
                "r5write /myfs/t/f50 - z 0 8 all 0")):
        volume.image.write_bytes(contents)
        if len(volume.leaves(index)) < 2:
            problems.append(f"{index} has one leaf: the test does not work")
        volume.break_index(index, how)
        time.sleep(max(0, now + 2 - time.time()))
        more, output = volume.session(f"old values, {index}", [
            (f"query {query}", False), (change, False), ("sync", False),
            (f"query {query}", None), ("checkfs", False)])
        # (a query that comes to the damage ends there)
        if DAMAGED.findall(output) != [index]:
            more.append("the damage was not found")
        found = re.findall(r"^  (/myfs/t/\S+)$", output, re.M)
        if found.count("/myfs/t/f50") != 1:
            more.append(f"found {found.count('/myfs/t/f50')} times")
        problems += [f"old values, {index}: {p}" for p in more]
    volume.data = volume.whole.read_bytes()
    volume.find_nodes()

    # The tree is sound, and one block of it could not be read once.
    skipped = 0
    for skip in range(100):
        volume.restore()
        statuses: dict = {}
        name = f"old value of R5:more, block {skip}"
        more, output = volume.session("old value of an attribute", [
            ("query R5:more==bbbbbbbb", False), (f"r5noblock {skip}", False),
            ("r5write /myfs/t/f1 R5:more z 0 8 all 0", None),
            ("r5noblock used", None), ("query R5:more==bbbbbbbb", None),
            ("checkfs", False)], statuses=statuses)
        if statuses["r5noblock used"] != 0:
            break
        if DAMAGED.findall(output) != ["R5:more"]:
            continue
        skipped += 1
        found = len(re.findall(r"^  /myfs/t/f1$", output, re.M))
        if found != 1:
            more.append(f"found {found} times")
        if '"R5:more" was left alone' not in output:
            more.append("checkfs did not make it again")
        later, output = volume.session("old value, again", [("checkfs", False)])
        if WRONG.search(output):
            later.append("there is still damage")
        problems += [f"{name}: {p}" for p in more + later]
    if skipped == 0:
        problems.append("old value of an attribute: the test does not work")
    return problems


def passing(volume: Volume) -> list[str]:
    """Without memory, or space on the disk, the change is taken back. The index
    is not to blame."""
    problems = []
    for command in ("touch /myfs/t/new", "mkdir /myfs/t/dir",
            "mv /myfs/t/f3 /myfs/t/zz", "mv -f /myfs/t/f4 /myfs/t/f5",
            "rm -f /myfs/t/f6", "r5size /myfs/t/f10 5000 all 0",
            "r5write /myfs/t/f7 R5:data z 0 8 all 0",
            "r5rmattr /myfs/t/f9 R5:more", "r5write /myfs/t/f7 R5:more z 0 "
            "3000 all 0"):
        skip = 0
        while True:
            volume.restore()
            statuses: dict = {}
            name = f"no memory for {command}"
            more, output = volume.session(name, [
                (f"r5noblock {skip} memory", False), (command, None),
                ("r5noblock used", None), ("sync", False), ("checkfs", False)],
                statuses=statuses)
            if DAMAGED.search(output):
                more.append("an index is called damaged")
            # The file is gone, and only its last part, with its attributes, is
            # left to checkfs: all of it, or nothing.
            left = command.startswith(("rm", "mv -f")) and re.search(
                r'"R5:data": 1 entries name a node', output)
            if left and re.search(r"[1-9]\d* blocks could be freed", output):
                left = "invalid b+tree" not in output
            if WRONG.search(output) and not left:
                more.append("an index has a part of it")
            if left:
                again, output = volume.session(f"{name}, again", [
                    ("checkfs", False)])
                if WRONG.search(output):
                    again.append("there is still damage")
                more += again
            problems += [f"{name}, block {skip}: {p}" for p in more]
            if statuses["r5noblock used"] != 0 or skip == 100:
                break
            skip += 1
        if skip < 3 or skip == 100:
            problems.append(f"{name}: {skip} blocks: the test does not work")

    volume.restore()
    statuses = {}
    more, output = volume.session("full disk", [("r5full /myfs/big", None),
        *((f"touch /myfs/t/a-long-name-for-a-new-file-{i}", None)
            for i in range(60)),
        *((f"r5write /myfs/t/f{i} R5:more {'xyz'[i % 3]} 0 {150 + i} all 0",
            None) for i in range(60)),
        *((f"rm -f /myfs/t/f{i}", False) for i in range(20)),
        ("sync", False), ("checkfs", False)], statuses=statuses)
    if all(status == 0 for command, status in statuses.items()
            if command.startswith("touch")):
        more.append("the disk was not full")
    if DAMAGED.search(output) or WRONG.search(output):
        more.append("an index is damaged")
    return problems + [f"full disk: {p}" for p in more]


def sync(volume: Volume) -> list[str]:
    """Files wait for an index that had no memory, and then it is damaged: they
    do not wait any more."""
    volume.restore()
    volume.break_index("last_modified", "leaves")
    files = [f"r5size /myfs/t/f{i} 7000 all 0" for i in range(12)]
    problems, output = volume.session("sync", [
        ("r5fail insert 1000", False), *((file, False) for file in files),
        ("r5fail left", True), ("sync", False), ("query size==7000", False),
        ("checkfs", False), ("query size==7000", False)])
    found = len(re.findall(r"^  /myfs/t/f\d+$", output, re.M))
    if found != 24:
        problems.append(f"{found} of 24 files found")
    if DAMAGED.findall(output) != ["last_modified"]:
        problems.append("the damage was not found once")
    if re.search(r"old size or date of", output):
        problems.append("files still wait")
    return problems


def behind(volume: Volume) -> list[str]:
    """checkfs makes the index again while the size of a file is not on the disk
    yet (#6124), and that size comes after it."""
    volume.restore()
    volume.break_index("size", "leaves")
    problems, output = volume.session("behind", [("r5contents hold", False),
        ("r5write /myfs/t/f11 - n 0 30000 all 0", False), ("checkfs", False),
        ("query size==30000", False), ("r5saver /myfs", False),
        ("query size==30000", False), ("checkfs", False)])
    if WRONG.search(output.rpartition("query")[2].rpartition("Recreating")[2]):
        problems.append("there is still damage")
    if output.count("  /myfs/t/f11\n") != 1:
        problems.append("the size came to the index too early, or not at all")
    return problems + volume.repaired("behind",
        {f"f{i}" for i in range(volume.files)}, {})


def gone(volume: Volume) -> list[str]:
    """An index that is removed is not a damaged one any more, and resizefs waits
    for checkfs."""
    problems = []
    for how, resize in (("leaves", True), ("header", True)):
        volume.restore()
        volume.break_index("R5:data", how)
        more, output = volume.session(f"removed, {how}", [
            ("r5write /myfs/t/f7 R5:data z 0 8 all 0", False),
            ("r5shrink /myfs 0", None), ("r5rmindex R5:data", False),
            ("r5shrink /myfs 1", None),
            ("mkindex R5:data", False),
            ("r5write /myfs/t/f7 R5:data y 0 8 all 0", False),
            ("query R5:data==yyyyyyyy", False), ("checkfs", False)])
        if output.count("run checkfs first") != 1:
            more.append("resizefs did not wait")
        if len(re.findall(r"^  /myfs/t/f7$", output, re.M)) != 1:
            more.append("the new index does not work")
        if DAMAGED.findall(output) != ["R5:data"]:
            more.append("the damage was not found once")
        problems += [f"{how}: {p}" for p in more]
    return problems


FAULTS = ("r5noblock {}", "r5noblock {} memory", "r5noread {}",
    "r5noread {} memory", "r5noread {} 2", "r5noread {} 3")
VALUES = ("zzzzzzzz", "bbbbbbbb", "dddddddd")


def values(output: str) -> list[set[str]]:
    """What the queries for VALUES found, for each time they were asked."""
    found = [set(re.findall(r"^  /myfs/t/(\S+)$", part, re.M))
        for part in output.split("asked R5:more")[1:]]
    return [{f"{value}{file}" for value, files in
            zip("zbd", found[at:at + 3]) for file in files & {"f1", "f3"}}
        for at in range(0, len(found), 3)]


def survives(volume: Volume) -> list[str]:
    """A block cannot be had once, and the index does without a change: after a
    restart it is still known that it is not whole."""
    # (a longer one is not in the inode, but in a file of its own)
    return [problem for old, new in ((8, 8), (3000, 3000), (3000, 8),
            (3000, 0), (8, 0))
        for problem in after_change(volume, old, new)]


def after_change(volume: Volume, old: int, new: int) -> list[str]:
    volume.restore()
    problems, _ = volume.session("a restart, prepare", [
        (f"r5write /myfs/t/f{i} R5:more {letter} 0 {old} all 0", False)
        for i, letter in ((1, "b"), (3, "d")) if old != 8] + [("sync", False)])
    contents = volume.image.read_bytes()
    ask = [command for value in VALUES for command in
        (("r5say asked R5:more", False), (f"query R5:more=={value}*", False))]
    left = {}
    folder_missed = 0
    # (all of them take minutes, and the others are the same for each length)
    faults = FAULTS if (old, new) == (8, 8) else FAULTS[::2] + FAULTS[-1:]
    inode = volume.inodes["R5:more"] // volume.block_size
    for fault in faults:
        for skip in range(400):
            volume.image.write_bytes(contents)
            name = f"{old} to {new} bytes, {fault.format(skip)}"
            used = f"{fault.split()[0]} used"
            change = f"r5write /myfs/t/f1 R5:more z 0 {new} all 0" if new \
                else "r5rmattr /myfs/t/f1 R5:more"
            statuses: dict = {}
            more, output = volume.session("a restart, before", [
                (fault.format(skip), False), (change, None), (used, None),
                ("r5write /myfs/t/f3 R5:more z 0 8 all 0", False)],
                statuses=statuses)
            marked = volume.marked("R5:more")
            later, after = volume.session("a restart, after", [*ask,
                ("checkfs", False), *ask, ("checkfs", False)])
            more += later
            before_check, wanted = values(after)
            if "The folder of the indices of volume" in output:
                # (there is no mark, and the log says to run checkfs)
                folder_missed += 1
                if not fault[-1].isdigit():
                    more.append("the folder was not read a second time")
                problems += [f"{name}: {p}" for p in more]
                continue
            if change not in statuses:
                return [*problems, *(f"{name}: {p}" for p in more)]
            made = {"zf3", "zf1"} if new else {"zf3"}
            # (whether the change was made is not known after an error)
            if wanted != made and (statuses[change] == 0
                    or wanted != {"zf3", "bf1"}):
                more.append(f"found {sorted(wanted)} after checkfs")
            if before_check - wanted:
                more.append(f"wrong files: {sorted(before_check - wanted)}")
            if not marked and before_check != wanted:
                more.append("files are missing, and nothing says so")
            if fault == "r5noread {}" and DAMAGED.search(output) \
                    and f"could not read inode: {inode}:" in output:
                more.append("one failed read of its inode is called damage")
            if marked and "invalid b+tree" not in after:
                more.append("checkfs did not make it again")
            if marked and DAMAGED.findall(output) != ["R5:more"]:
                more.append("the log does not say so")
            problems += [f"{name}: {p}" for p in more]
            if marked:
                left.setdefault(fault, skip)
            if statuses[used] != 0:
                break
        else:
            problems.append(f"{fault}: too many blocks")
    if folder_missed == 0 or folder_missed > 6:
        problems.append(f"{folder_missed} times no folder of the indices")
    # (a passing error that is known as one is taken back)
    if not left or any("memory" in fault for fault in left) or (
            (old, new) == (8, 8) and len({"r5noblock {}", "r5noread {}"}
                & set(left)) < 2):
        problems.append(f"left alone after {left}: the test does not work")
    return problems + (mark_cut(volume, left, ask) if (old, new) == (8, 8)
        else [])


def mark_cut(volume: Volume, left: dict, ask: list) -> list[str]:
    """The power goes at any write: the mark is on the disk with the first
    change that is not in the index, or before."""
    problems = []
    record = volume.work / "mark-record.bin"
    marks = in_time = 0
    for fault, skip in left.items():
        volume.restore()
        before = volume.image.read_bytes()
        record.write_bytes(b"")
        more, _ = volume.session("a cut, record", [(fault.format(skip), False),
            ("r5write /myfs/t/f1 R5:more z 0 8 all 0", False),
            ("r5noread used", None),
            # (the log goes to the disk, without the marks of a sync)
            ("r5fsync /myfs/t/f1", False), ("sync", False),
            ("r5write /myfs/t/f3 R5:more z 0 8 all 0", False)],
            env={"R5_WRITE_RECORD": str(record)})
        problems += more
        # (the inode of the index could not be read, also not for the mark: that
        # comes with the sync)
        late = fault[-1].isdigit()
        data = record.read_bytes()
        disk = bytearray(before)
        position = number = 0
        while position < len(data):
            pos, size = struct.unpack_from("<qq", data, position)
            position += 16
            if pos < 0:
                continue
            disk[pos:pos + size] = data[position:position + size]
            position += size
            number += 1
            volume.image.write_bytes(disk)
            name = f"{fault.format(skip)}, the power goes after {number}"
            more, _ = volume.session("a cut, mount", [("sync", False)])
            marked = volume.marked("R5:more")
            marks += marked
            in_time += marked and not late
            later, output = volume.session("a cut, after", [*ask,
                *((f"r5read /myfs/t/{file} R5:more {file}.bin", False)
                    for file in ("f1", "f3")), ("checkfs", False), *ask])
            found, repaired = values(output)
            # (without the mark, checkfs would not make the index again)
            wanted = {(volume.work / f"{file}.bin").read_text()[0] + file
                for file in ("f1", "f3")}
            if not marked and late:
                wanted = repaired = found
            if repaired != wanted:
                more.append(f"{sorted(repaired)} after checkfs")
            if found - wanted or (not marked and found != wanted):
                more.append(f"{sorted(found)}, and {sorted(wanted)} is right")
            problems += [f"{name}: {p}" for p in more + later]
    if marks == 0 or in_time == 0:
        problems.append("no mark was written: the test does not work")
    return problems


def marked_before(volume: Volume) -> list[str]:
    """The disk says that files are missing: nothing goes in the index until
    checkfs has made it again."""
    volume.restore()
    volume.damage(volume.tree("R5:more"), bytes(4))
    before = volume.contents("R5:more")
    change = "r5write /myfs/t/f1 R5:more z 0 8 all 0"
    problems, output = volume.session("marked, first", [
        (change, False), ("r5write /myfs/t/f3 R5:more z 0 8 all 0", False)])
    if DAMAGED.findall(output) != ["R5:more"]:
        problems.append("the log does not say it once")
    if volume.contents("R5:more") != before:
        problems.append("the index was changed")
    more, output = volume.session("marked, then", [
        ("query R5:more==bbbbbbbb", False), ("r5shrink /myfs 1", None),
        ("checkfs", False), ("query R5:more==zzzzzzzz", False)])
    if output.count("run checkfs first") != 1:
        more.append("resizefs did not wait")
    first, _, last = output.partition("run checkfs first")
    if "  /myfs/t/f1\n" in first:
        more.append("a search gives a wrong file")
    if not {"f1", "f3"} <= set(re.findall(r"^  /myfs/t/(\S+)$", last, re.M)):
        more.append("the index is not whole")
    return [f"marked: {p}" for p in problems + more]


def other_length(volume: Volume) -> list[str]:
    """A value that is no number of this length is not in an index of numbers,
    and checkfs has the same rule."""
    volume.restore()
    ask = ("query R5:number>=0", False)
    commands = [("mkindex -t int32 R5:number", False)]
    for sizes in ((4,), (3,), (4, 3), (3, 4), (4, 8), (8, 4), (4, 8, 4),
            (3000, 4), (4, 3000, 4), (3000, 4, 3)):
        for size in sizes:
            commands += [(f"r5write /myfs/t/f1 R5:number a 0 {size} all 0",
                False), ("sync", False)]
            # (a write does not make it shorter)
        commands += [("checkfs", False), ("r5rmattr /myfs/t/f1 R5:number",
            False), ("checkfs", False), ("r5say asked", False), ask]
    problems, output = volume.session("another length", commands)
    if WRONG.search(output) or DAMAGED.search(output):
        problems.append("the index is damaged")
    if re.search(r"^  /myfs/t/", output.partition("asked")[2], re.M):
        problems.append("the file is still found")
    return [f"another length: {p}" for p in problems]


def no_mark(volume: Volume) -> list[str]:
    """The index cannot be opened, more than once, and the change goes on
    without it: the mark follows later, when it can be read again."""
    problems = []
    found = 0
    for skip in range(400):
        volume.restore()
        statuses: dict = {}
        change = "r5write /myfs/t/f1 R5:more z 0 8 all 0"
        more, output = volume.session("no mark", [
            (f"r5noread {skip} 6", False), (change, None),
            ("r5noread used", None), ("sync", False)], statuses=statuses)
        if DAMAGED.search(output):
            found += 1
            if not volume.marked("R5:more"):
                more.append("the mark did not follow")
        problems += [f"no mark, block {skip}: {p}" for p in more]
        if statuses["r5noread used"] != 0:
            if found == 0:
                problems.append("no mark: no damage, the test does not work")
            return problems
    return [*problems, "no mark: too many blocks"]


def folder_unreadable(volume: Volume) -> list[str]:
    """A part of the folder of the indices cannot be read, or is not there, and
    that does not pass: the work goes on without those indices."""
    volume.restore()
    # (too many for one node; "last_modified", "name" and "size" come last)
    problems, _ = volume.session("many indices", [
        *((f"mkindex R5:a-long-name-for-an-index-{i}", False)
            for i in range(150)), ("sync", False)])
    contents = volume.image.read_bytes()
    folder = volume.run_at(512 + 124)[0]
    runs = [struct.unpack_from("<iHH", contents, folder + 72 + 8 * i)
        for i in range(12)]
    blocks = [(group << volume.ag_shift) + start + i
        for group, start, length in runs for i in range(length)]
    met = {"read": 0, "found": 0}
    for how, block in [*(("read", block) for block in blocks),
            *(("found", i) for i in range(1, 12) if runs[i][2] != 0)]:
        volume.image.write_bytes(contents)
        if how == "found":
            # (the size stays, so this is a stream that is too short)
            volume.damage(folder + 72 + 8 * block, bytes(8 * (12 - block)))
        name = f"block {block} of the folder is not {how}"
        change = [(command, False) for command, _ in CHANGES]
        more, output = volume.session(name, [(f"r5noread at {block}", False),
            *change, ("sync", False), ("r5noread used", None)]
            if how == "read" else [*change, *((f"r5write /myfs/t/f1 "
                f"R5:a-long-name-for-an-index-{i} z 0 8 all 0", False)
                for i in range(150)), ("sync", False),
            *((f"query R5:a-long-name-for-an-index-{i}==*", None)
                for i in range(150))])
        if "volume doesn't have indices" in output:
            continue
        told = output.count("The folder of the indices of volume")
        if told > 1:
            more.append(f"the log says it {told} times")
        met[how] += told
        if how == "found":
            if told and "reading query failed" not in output:
                more.append("it looks as if there is no such index")
        else:
            again, _ = volume.session(f"{name}, repair", [("checkfs", False)])
            later, output = volume.session(f"{name}, repaired", [
                ("checkfs", False), ("query name==new", False)])
            more += again + later
            if WRONG.search(output):
                more.append("there is still damage")
            if not re.search(r"^  /myfs/t/new$", output, re.M):
                more.append("the new file is not found after checkfs")
        problems += [f"{name}: {p}" for p in more]
    if 0 in met.values():
        problems.append(f"{met}: the test does not work")

    # The inode of an index cannot be read, and a moment later it can.
    volume.restore()
    block = volume.inodes["name"] // volume.block_size
    more, output = volume.session("the inode of name", [
        (f"r5noread at {block}", False), ("touch /myfs/t/new", False),
        ("r5noread used", False), ("checkfs", False),
        ("query name==new", False)])
    if DAMAGED.findall(output) != ["name"]:
        more.append("the damage was not found once")
    if not re.search(r"^  /myfs/t/new$", output, re.M):
        more.append("the new file is not found after checkfs")
    return problems + [f"the inode of name: {p}" for p in more]


def shared(volume: Volume) -> list[str]:
    """checkfs found that a file has the same blocks as an index. Nothing is
    written there, also not after the index could not be read for a while."""
    volume.restore()
    volume.break_index("R5:data", "last leaf")
    index = volume.inodes["R5:data"]
    length = volume.run_at(index + 72)[1]
    volume.damage(volume.own + 72, volume.data[index + 72:index + 80])
    for at in (96, 136):
        volume.damage(volume.own + 72 + at, struct.pack("<q", length))
    change = "r5write /myfs/t/f1 R5:data z 0 8 all 0"
    before = volume.contents("R5:data")
    problems, output = volume.session("shared", [("checkfs", None),
        # (so that its inode leaves the memory)
        ("ls /myfs/t", False), (f"r5noread at {index // volume.block_size}",
            False), (change, False), ("r5noread used", False),
        ("sync", False), (change, False)])
    if "something else uses its blocks" not in output:
        problems.append("checkfs did not say so")
    if volume.contents("R5:data") != before:
        problems.append("the blocks were written")
    return [f"shared: {p}" for p in problems]


def folder_blocks(volume: Volume) -> list[str]:
    """An index claims the blocks of a folder. The folder keeps its magic
    number: without it the folder cannot be opened."""
    problems = []
    volume.restore()
    folder = volume.inode("t")
    run = volume.data[folder + 72:folder + 80]
    at = volume.run_at(folder + 72)[0]
    volume.damage(volume.inodes["R5:data"] + 72, run)
    volume.damage(volume.inodes["R5:data"] + 72 + 136,
        struct.pack("<q", 64 * NODE))
    # The new value belongs in the last node, and that one is damaged.
    volume.inodes["t"] = folder
    volume.nodes["t"] = [at + first
        for first in range(0, volume.run_at(folder + 72)[1], NODE)]
    volume.break_index("t", "last leaf")
    del volume.inodes["t"], volume.nodes["t"]
    change = ("r5write /myfs/t/f1 R5:data z 0 8 all 0", False)
    more, output = volume.session("the blocks of a folder", [change,
        ("sync", False), ("r5read /myfs/t/f1 R5:data f1.bin", False)])
    if DAMAGED.findall(output) != ["R5:data"]:
        more.append("the damage was not found")
    if output.count("does not know yet") != 1:
        more.append("the log does not say once that there is no mark")
    if volume.read(at, 4) != volume.data[at:at + 4]:
        more.append("the folder has no magic number any more")
    # checkfs says what is wrong, and after that nothing is written in it,
    # also not when a block cannot be read for a while
    for skip in range(0, 40):
        again, output = volume.session("a folder, checkfs", [("checkfs", None),
            (f"r5noread {skip} 6", False), (change[0], None),
            ("r5noread used", None), ("sync", False),
            ("r5read /myfs/t/f1 R5:data f1.bin", False)])
        more += again
        if volume.read(at, 4) != volume.data[at:at + 4]:
            more.append(f"no magic number after checkfs, block {skip}")
            break
    problems += [f"the blocks of a folder: {p}" for p in more]

    volume.restore()
    volume.damage(at, bytes(4))
    statuses: dict = {}
    more, output = volume.session("a folder without its number", [
        (change[0], None), ("checkfs", None)], statuses=statuses)
    if statuses[change[0]] == 0:
        more.append("it can be opened")
    return problems + [f"a folder without its number: {p}" for p in more]


def half_filled(volume: Volume) -> list[str]:
    """checkfs is stopped: what it did not make to its end is left alone at once,
    not only after the next mount."""
    problems = []
    for nodes in (0, 30):
        volume.restore()
        volume.break_index("R5:data", "header")
        more, output = volume.session(f"stopped after {nodes}", [
            (f"r5stopcheck {nodes}", False), ("r5shrink /myfs 1", None),
            ("r5write /myfs/t/f2 R5:data z 0 8 all 0", False),
            ("checkfs", False), ("query R5:data==zzzzzzzz", False)])
        if '"R5:data" is not repaired' in output:
            if output.count("run checkfs first") != 1:
                more.append("resizefs did not wait")
            # (first that it cannot be opened, and then that files are missing)
            if DAMAGED.findall(output) != ["R5:data"] * 2:
                more.append("the log does not say so")
        else:
            more.append("nothing says that it is not whole")
        if not re.search(r"^  /myfs/t/f2$", output, re.M):
            more.append("the change is not in it")
        problems += [f"stopped after {nodes}: {p}" for p in
            more + volume.missing(f"stopped after {nodes}")]
    return problems


def wrong_type(volume: Volume) -> list[str]:
    """An index of BFS with another type cannot have what belongs in it: files
    can still be made, and the other indices are right."""
    problems = []
    for index in MAIN:
        volume.restore()
        name = f"an int32 for {index}"
        more, output = volume.session(name, [(f"r5rmindex {index}", False),
            (f"mkindex -t int32 {index}", False),
            *((command, False) for command, _ in CHANGES),
            # (as long as a number)
            ("touch /myfs/t/four", False), ("mv /myfs/t/four /myfs/t/five5",
                False), ("mv /myfs/t/five5 /myfs/t/four", False),
            ("rm -f /myfs/t/four", False), ("sync", False),
            ("checkfs", False), ("checkfs", False),
            *((f"query {other}", False) for other in ("name==new",
                "size==5000", "last_modified>=0", "R5:data==zzzzzzzz")),
            (f"r5shrink /myfs 1", None)])
        if DAMAGED.search(output) or WRONG.search(output):
            more.append("an index is called damaged")
        found = re.findall(r"^  /myfs/t/(\S+)$", output, re.M)
        for file, times in (("new", 2), ("f10", 2), ("f7", 2)):
            if found.count(file) != times - (index == "last_modified") \
                    - (file == "new" and index == "name") \
                    - (file == "f10" and index == "size"):
                more.append(f"{file} is found {found.count(file)} times")
        problems += [f"{name}: {p}" for p in more]

    # These are as long, and have always been kept up to date.
    for index, query, old in (("size", "size==5000", "size==8000"),
            ("last_modified", "last_modified>=0", None)):
        volume.restore()
        name = f"an uint64 for {index}"
        # (S_LONG_LONG_INDEX and S_ULONG_LONG_INDEX)
        at = volume.inodes[index]
        mode = struct.unpack_from("<I", volume.data, at + 20)[0]
        volume.damage(at + 20, struct.pack("<I", mode ^ 0o30000000))
        volume.damage(at + 60, b"GLLU")
        volume.damage(volume.tree(index) + 12, struct.pack("<I", 4))
        more, output = volume.session(name, [("r5size /myfs/t/f10 8000 all 0", False), ("sync", False),
            ("r5size /myfs/t/f10 5000 all 0", False), ("sync", False),
            (f"query {query}", False),
            *([("r5say old", False), (f"query {old}", False)] if old else [])])
        first, _, last = output.partition("old\n")
        if not re.search(r"^  /myfs/t/f10$", first, re.M):
            more.append("the file is not found")
        if re.search(r"^  /myfs/t/f10$", last, re.M):
            more.append("the old value is still there")
        problems += [f"{name}: {p}" for p in more]
    return problems


def entry_gone(volume: Volume) -> list[str]:
    """checkfs removes an index whose inode is gone: it is not a damaged one any
    more, nor is a new one."""
    volume.restore()
    volume.damage(volume.inodes["R5:data"], bytes(volume.block_size))
    problems, output = volume.session("no inode", [
        ("r5write /myfs/t/f7 R5:data z 0 8 all 0", False), ("checkfs", None),
        ("r5shrink /myfs 1", None), ("mkindex R5:data", False),
        ("r5write /myfs/t/f7 R5:data y 0 8 all 0", False),
        ("query R5:data==yyyyyyyy", False), ("checkfs", False)])
    if DAMAGED.findall(output) != ["R5:data"]:
        problems.append("the damage was not found once")
    if "run checkfs first" in output:
        problems.append("resizefs still waits")
    if not re.search(r"^  /myfs/t/f7$", output, re.M):
        problems.append("the new index is not used")
    return [f"no inode: {p}" for p in problems]


def query_ends(volume: Volume) -> list[str]:
    """A search that comes to damage says so, once."""
    problems = []
    for index, query in (("R5:data", "R5:data==*"), ("name", "name==*"),
            ("last_modified", "last_modified>=0"),
            ("R5:data", '((R5:data==*)||(name=="f1"))')):
        for how in ("leaves", "last leaf", "header"):
            volume.restore()
            volume.break_index(index, how)
            more, output = volume.session(f"{query}, {how}", [
                (f"query {query}", False), ('query name=="f119"', False)]
                if index != "name" else [(f"query {query}", False)])
            if output.count("reading query failed") != 1:
                more.append("it looks like all of it")
            if output.count("Files can be missing from the answer") != 1:
                more.append("the log does not say it once")
            if "||" in query and not re.search(r"^  /myfs/t/f1$", output, re.M):
                more.append("the other half of the question is not answered")
            problems += [f"{query}, {how}: {p}" for p in more]
    # The other half has all the files that can be in the answer.
    for query in ('((R5:data!=x)&&(name=="f0"))', '((name=="f0")&&(R5:data!=x))'):
        volume.restore()
        # (a string: the parser cannot compare raw data)
        node = volume.inode("f0")
        at = volume.data.index(b"TWAR\x07\0\x08\0R5:data", node)
        volume.damage(at, b"RTSC")
        volume.break_index("R5:data", "header")
        more, output = volume.session(query, [(f"query {query}", False)])
        if "reading query failed" in output or "Files can be missing" in output:
            more.append("a whole answer ends with an error")
        if not re.search(r"^  /myfs/t/f0$", output, re.M):
            more.append("the file is not found")
        problems += [f"{query}: {p}" for p in more]
    volume.restore()
    more, output = volume.session("queries without damage", [
        ("query R5:none==1", False), ("query name==nobody", False),
        (f"query name=={'n' * 250}", False), ("query size>=0", False)])
    if "reading query failed" in output:
        more.append("a search without damage says that it failed")
    return problems + more


def duplicate_nodes(volume: Volume, contents: bytes, index: str) \
        -> list[tuple[int, int]]:
    """The first two nodes with the files of each value that has more files
    than fit in one."""
    found = []
    for leaf in volume.leaves(index):
        count, length = struct.unpack_from("<HH", contents, leaf + 24)
        values = leaf + (28 + length + 7) // 8 * 8 + 2 * count
        for value in struct.unpack_from(f"<{count}q", contents, values):
            if value >> 62 & 3 != 2:
                continue
            first = volume.nodes[index][(value & ((1 << 62) - 1)) // NODE]
            right = struct.unpack_from("<q", contents, first + 8)[0]
            if right != -1:
                found.append((first, volume.nodes[index][right // NODE]))
    return found


def same_value(volume: Volume) -> list[str]:
    """Many files have the same value, and a part of that list is damaged. The
    search says that files are missing, and still finds the other values."""
    volume.restore()
    problems, _ = volume.session("many of one size", [
        ("r5batch /myfs/t s 200", False), ("r5batch /myfs/t s 400 200", False),
        ("r5write /myfs/t/big - n 0 9000 all 0", False), ("sync", False)])
    contents = volume.image.read_bytes()
    before, volume.data = volume.data, contents
    volume.find_nodes()
    lists = duplicate_nodes(volume, contents, "size")
    volume.data = before
    volume.find_nodes()
    if not lists:
        return [*problems, "no list has two nodes: the test does not work"]
    first, second = lists[0]
    query = ("query size>=0", False)
    bad_link = struct.pack("<q", 12345)
    for name, damage, bad_block in (
            ("a wrong link", (first + 8, bad_link), None),
            ("the first is not read", None, first),
            ("the second is not read", None, second),
            ("too many files", (second + 16, struct.pack("<q", 999)), None)):
        volume.image.write_bytes(contents)
        if damage is not None:
            volume.damage(*damage)
        more, output = volume.session(name, [query] if bad_block is None else
            [("ls /myfs", False),
            (f"r5noread at {bad_block // volume.block_size}", False), query,
            ("r5noread used", False)])
        if output.count("reading query failed") != 1:
            more.append("it looks like all of it")
        if output.count("Files can be missing from the answer") != 1:
            more.append("the log does not say it once")
        if not re.search(r"^  /myfs/t/big$", output, re.M):
            more.append("a file with another size is not found")
        problems += [f"{name}: {p}" for p in more]
    return problems


def remove_unread(volume: Volume) -> list[str]:
    """A file is removed while a block cannot be read, or without memory. It
    goes with all that is in the indices, or it stays. When it is gone already
    and its blocks could not be freed, an index can still name it: they stay in
    use until checkfs then."""
    volume.restore()
    # (both are too large for the inode)
    problems, _ = volume.session("a file with attributes", [
        ("touch /myfs/t/gone", False),
        ("r5write /myfs/t/gone R5:data q 0 3000 all 0", False),
        ("r5write /myfs/t/gone R5:more q 0 3000 all 0", False),
        ("sync", False)])
    contents = volume.image.read_bytes()
    before, volume.data = volume.data, contents
    inode = volume.inode("gone") // volume.block_size
    volume.data = before
    for memory in (" memory", ""):
        for skip in range(200):
            volume.image.write_bytes(contents)
            name = f"remove{memory}, {skip}"
            statuses = {}
            more, output = volume.session(name, [
                (f"r5noread {skip}{memory}", False), ("rm /myfs/t/gone", None),
                ("r5noread used", None), ("sync", False)], statuses=statuses)
            if statuses["r5noread used"] != 0:
                if skip < 10:
                    problems.append(f"{name}: the test does not work")
                break
            in_use = volume.read(volume.block_size + inode // 8, 1)[0] \
                >> inode % 8 & 1
            again, later = volume.session(f"{name}, after", [
                ("query R5:data==q*", False), ("query R5:more==q*", False),
                ("query name==gone", False), ("checkfs", False)])
            more += again
            told = DAMAGED.search(output)
            if memory and told:
                more.append("without memory, an index is left alone")
            if not told and WRONG.search(later):
                if not in_use:
                    more.append("an index has a file that is gone")
                again, later = volume.session(f"{name}, repaired",
                    [("checkfs", False)])
                more += again
                if WRONG.search(later) or not re.search(
                        r"\b0 blocks could be freed", later):
                    more.append("checkfs did not repair it")
            problems += [f"{name}: {p}" for p in more]
        else:
            problems.append(f"remove{memory}: there was no end")
    return problems


def folder_not_read(volume: Volume) -> list[str]:
    """A folder that cannot be read is not an empty one: it is not removed."""
    volume.restore()
    contents = volume.image.read_bytes()
    # (its tree has more than one node)
    runs = (volume.run_at(volume.inode("t") + 72 + 8 * i) for i in range(12))
    blocks = [(at + first) // volume.block_size for at, length in runs
        for first in range(0, length, volume.block_size)]
    inode = volume.inode("t") // volume.block_size
    problems = []
    refused = set()
    for block, error in itertools.product((inode, *blocks), ("", " timeout")):
        volume.image.write_bytes(contents)
        statuses = {}
        more, output = volume.session(f"block {block} of a folder", [
            (f"r5noread at {block}{error}", False), ("r5rmdir /myfs/t", True),
            ("r5noread used", None), ("sync", False)], statuses=statuses)
        if statuses["r5noread used"] == 0:
            refused.add(block)
            if "not empty" in output.lower():
                more.append("the reason was not told")
        again, output = volume.session(f"block {block} of a folder, after", [
            ("ls /myfs/t/f1", False), ("checkfs", False)])
        more += again
        if WRONG.search(output):
            more.append("there is damage")
        problems += [f"block {block}{error}: {p}" for p in more]
    if inode not in refused or len(refused) == 1:
        problems.append("the blocks were not asked for: the test does not work")
    return problems


def not_opened_again(volume: Volume) -> list[str]:
    """checkfs cannot repair an index that cannot be opened: no change tries to
    open it again."""
    counts = []
    problems = []
    for changes_after in (False, True):
        volume.restore()
        volume.damage(volume.tree("R5:data"), bytes(1024))
        size = volume.inodes["R5:data"] + 72 + 136
        volume.damage(size, struct.pack("<q",
            struct.unpack_from("<q", volume.data, size)[0] + (1 << 20)))
        more, output = volume.session("not repaired", [("checkfs", None),
            *((f"r5write /myfs/t/f{i} R5:data z 0 8 all 0", False)
                for i in range(5) if changes_after)])
        problems += more
        counts.append(output.count("corrupt!"))
    if counts[0] != counts[1]:
        problems.append(f"opened {counts[1] - counts[0]} times again")
    return problems


TESTS = (("changes go on", changes), ("each change", first),
    ("no half change", half), ("old values", reused),
    ("no memory, a full disk", passing),
    ("files that wait", sync), ("a size that waits", behind),
    ("the index is removed", gone),
    ("after a restart", survives), ("marked before", marked_before),
    ("another length", other_length), ("no mark at first", no_mark),
    ("checkfs is stopped", half_filled), ("another type", wrong_type),
    ("its inode is gone", entry_gone), ("a search ends at it", query_ends),
    ("not opened again", not_opened_again),
    ("files with the same value", same_value),
    ("a file is removed, and a block is not read", remove_unread),
    ("a folder that is not read", folder_not_read),
    ("a bad block in the folder of the indices", folder_unreadable),
    ("the blocks of a folder", folder_blocks),
    ("the blocks of a file", shared))


def run(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        result) -> None:
    work = work / "damaged-index"
    host.clean(work)
    work.mkdir()
    volume = Volume(host, binary, work, env, 2048)
    for name, test in TESTS:
        name = f"a damaged index, {name}"
        print(f"== bfs: {name}")
        problems = volume.problems + test(volume)
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
                "look at Index::Update() in bfs; the logs are in "
                "generated/quality/bfs/run/damaged-index")
        else:
            result.passed.append(f"bfs: {name}")
