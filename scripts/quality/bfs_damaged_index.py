# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Work goes on while an index is damaged (#6093): it is left alone, the syslog
says so once, and checkfs makes it again. An error that passes, like no memory,
takes the change back, and the index is kept."""

from __future__ import annotations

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
                    volume.contents(index) == before), None))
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
    if volume.contents("name") != before:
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


TESTS = (("changes go on", changes), ("each change", first),
    ("no half change", half), ("old values", reused),
    ("no memory, a full disk", passing),
    ("files that wait", sync), ("a size that waits", behind),
    ("the index is removed", gone))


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
