# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""After a power cut no file shows what its blocks held before (#6124): the disk
has the size of a file that got longer only once the contents are there, too.
The file cache of these tests keeps the contents in memory, see
bfs-held-contents.cpp. The free blocks of the volume are full of Z."""

from __future__ import annotations

import pathlib
import re
import struct

import bfs_log

OLD = "Z"
HOLD = ("r5contents hold", False)
# Old contents are everywhere, and each test starts with "doc" on the disk.
BEFORE = [("r5fill /myfs/z Z 300", False), ("sync", False),
    ("rm /myfs/z", False), ("sync", False), ("sync", False),
    ("r5write /myfs/doc - o 0 20000 all 0", False),
    ("r5write /myfs/log - x 0 10 all 0", False), ("sync", False)]
# The log is written, and with it every transaction before: the contents are not.
LOG = [("r5write /myfs/log - x 0 10 all 0", False), ("r5fsync /myfs/log", False)]
SAVE = ("r5saver /myfs", False)


def write(path: str, letter: str, pos: int, length: int):
    path, _, attribute = path.partition(" ")
    return (f"r5write {path} {attribute or '-'} {letter} {pos} {length} all 0",
        False)


def start_of(path: str, contents: bytes | None, *versions: bytes) -> list[str]:
    """The file has the start of one of these."""
    if contents is None or any(version.startswith(contents)
            for version in versions):
        return []
    return bfs_log.only(path, contents, *versions)


def longer(crash) -> list[str]:
    """A new file, one that gets longer, zeros in a gap, a larger size, and an
    attribute that has blocks of its own."""
    whole = bytearray(b"n" * 30000 + b"m" * 9000 + bytes(90000 - 39000))
    whole[60001:65001] = b"g" * 5000
    whole = bytes(whole)
    doc = b"o" * 20000 + b"p" * 7001
    attribute = b"a" * 30000 + b"b" * 30000
    link = "/" + "l" * 200
    lengths = set()

    def judge(done, seen):
        lengths.add(len(seen["/myfs/new"] or b""))
        problems = start_of("new", seen["/myfs/new"], whole) \
            + start_of("doc", seen["/myfs/doc"], doc) \
            + start_of("attribute", seen["/myfs/doc A"], attribute)
        if len(seen["/myfs/doc"] or b"") < 20000:
            problems.append("doc is shorter than before")
        names = set(seen["/myfs/"] or {})
        if any(OLD in name for name in names):
            problems.append("the link has old contents")
        if "saved" in done:
            problems += bfs_log.only("new", seen["/myfs/new"], whole) \
                + bfs_log.only("doc", seen["/myfs/doc"], doc) \
                + bfs_log.only("attribute", seen["/myfs/doc A"], attribute)
            if link not in names:
                problems.append("the link is not whole")
        return problems

    crash.remove_after = ["/myfs/new", "/myfs/doc", "/myfs/link"]
    problems = crash.run([*BEFORE, HOLD], [
        write("/myfs/new", "n", 0, 30000), *LOG,
        ("r5contents page /myfs/new 6", False), *LOG,
        write("/myfs/new", "m", 30000, 9000),
        write("/myfs/doc", "p", 20000, 7001),
        write("/myfs/new", "g", 60001, 5000), *LOG, SAVE, *LOG,
        ("r5size /myfs/new 90000 all 0", False),
        write("/myfs/doc A", "a", 0, 30000), *LOG,
        write("/myfs/doc A", "b", 30000, 30000),
        (f"ln -s {link} /myfs/link", False), *LOG,
        SAVE, *LOG, crash.mark("saved"),
    ], ["/myfs/new", "/myfs/doc", "/myfs/doc A", "/myfs/"], judge)
    if not {0, len(whole)} <= lengths or len(lengths) < 3:
        problems.append(f"only these sizes were seen: {sorted(lengths)}")
    return problems


def cut(crash) -> list[str]:
    """A file that is cut and gets longer again, in more than one way."""
    versions = [b"o" * 20000, b"c" * 25000, b"c" * 3000 + bytes(12000),
        b"c" * 3000 + bytes(12000) + b"d" * 30000, b"e" * 40000,
        b"f" * 12000]
    crash.exact_indices = True
    crash.remove_after = ["/myfs/doc", "/myfs/part"]

    def judge(done, seen):
        problems = start_of("doc", seen["/myfs/doc"], *versions)
        if "part" in done:
            problems += bfs_log.only("part", seen["/myfs/part"], b"g" * 9000)
        if "again" in done:
            problems += start_of("doc", seen["/myfs/doc"], *versions[1:])
        if "saved" in done:
            problems += bfs_log.only("doc", seen["/myfs/doc"], versions[-1])
        return problems

    return crash.run([*BEFORE, HOLD], [
        # the power goes between the open and the close
        ("r5contents open /myfs/doc /myfs/log", False),
        write("/myfs/doc", "c", 0, 25000), SAVE, *LOG,
        ("r5contents open /myfs/doc /myfs/log create", False),
        write("/myfs/doc -cut", "c", 0, 25000), *LOG, SAVE, *LOG,
        crash.mark("again"),
        ("r5size /myfs/doc 3000 all 0", False), *LOG,
        ("r5size /myfs/doc 15000 all 0", False), *LOG,
        write("/myfs/doc", "d", 15000, 30000), *LOG,
        ("r5fsync /myfs/doc", False), *LOG,
        # another program cuts it while its contents are written
        write("/myfs/doc -cut", "e", 0, 40000),
        ("r5contents late /myfs/doc f 0 12000 cut", False), SAVE, *LOG,
        SAVE, *LOG, crash.mark("saved"),
        # what stays after a cut is safe after fsync(), too
        write("/myfs/part", "g", 0, 30000),
        ("r5contents during /myfs/part r5size /myfs/part 9000 all 0", False),
        ("r5fsync /myfs/part", False), crash.mark("part"), *LOG,
    ], ["/myfs/doc", "/myfs/part"], judge)


def shutdown(crash) -> list[str]:
    """What the kernel writes last, after the last sync (#6248): the size and
    the date of the file are in the indices as well, whenever it stops."""
    crash.exact_indices = True

    def judge(done, seen):
        whole = b"a" * 100 + b"b" * 100 + b"c" * 100
        if "all" in done:
            return bfs_log.only("trail", seen["/myfs/trail"], whole)
        return start_of("trail", seen["/myfs/trail"], whole)

    return crash.run([*BEFORE, HOLD], [
        write("/myfs/doc", "p", 20000, 7001), ("sync", False),
        *((f"r5contents trail /myfs/trail {letter}", False)
            for letter in "abc"),
        ("r5contents trail /myfs/doc q /myfs/log", False),
        ("chmod 600 /myfs/doc", None), *LOG, crash.mark("all"),
    ], ["/myfs/trail"], judge)


def dates(crash) -> list[str]:
    """The date of a file is not lost: not when the power goes after fsync(),
    and not when the index never takes it."""
    test = Sessions(crash, "dates")

    def found(output: str) -> list[str]:
        return re.findall(r"r5contents: date (\S+)", output)

    # (bfs_shell ends in the middle of a command)
    _, output = test.session("stop", [HOLD,
        ("r5contents stop /myfs/doc", None)])
    date = ("r5contents date /myfs/doc", False)
    after = test.check(date)
    if len(found(output)) != 1 or found(output) != found(after):
        test.problems.append(f"after fsync() the date was {found(output)}, and "
            f"after the power cut {found(after)}")

    # Reading the names of so many files lets the inode leave memory.
    problems, output = test.session("no close", [
        *((f"touch /myfs/m{i}", False) for i in range(60)), ("sync", False),
        # (the same size: nothing else writes the inode)
        ("r5fail start 1", False), write("/myfs/doc", "r", 0, 100),
        ("r5fail left", False), date, ("ls /myfs", False), date])
    dates = found(output)
    if len(dates) != 2 or dates[0] != dates[1]:
        problems.append(f"the close did not work, and the date was {dates}")

    more, output = test.session("refused", [("r5fail insert 1000", False),
        write("/myfs/doc", "r", 0, 30000), date])
    problems += more
    # (that index has the old date, which is for checkfs)
    more, after = test.session("after", [date])
    problems += more
    if len(found(output)) != 1 or found(output) != found(after):
        problems.append(f"the date was {found(output)}, and after a new mount "
            f"{found(after)}")
    return test.problems + problems


def told(crash) -> list[str]:
    """A program that watches a file hears at its close that it is longer, also
    when the size was saved before."""
    test = Sessions(crash, "told")
    problems, _ = test.session("told", [HOLD,
        ("r5contents told /myfs/doc", False),
        ("r5contents told /myfs/new", False)])
    # The contents are written once for each fsync().
    more, _ = test.session("once", [HOLD, ("r5contents once /myfs/doc", False),
        ("r5contents once /myfs/newer", False)])
    return test.problems + problems + more


def renamed(crash) -> list[str]:
    """A file takes the name of another one, as programs do to save: the old
    contents are there, or all of the new ones."""
    old, new = b"o" * 20000, b"n" * 25000
    late = b"p" * 8000 + b"q" * 9000
    filled = b"h" * 100 + b"i" * 24900
    seen_states = set()

    def judge(done, seen):
        contents = seen["/myfs/doc"]
        seen_states.add(contents)
        if contents == filled and seen["/myfs/doc A"] != b"z" * 30000:
            return ["the large attribute is not whole"]
        if "late" in done:
            return bfs_log.only("doc", contents, *((filled,)
                if "filled" in done else (late, filled)))
        if contents is not None and contents not in (old, new) \
                and len(contents) >= 8000 and late.startswith(contents):
            return []
        return bfs_log.only("doc", contents, *((new,) if "new" in done
            else (old, new)))

    problems = crash.run([*BEFORE, HOLD], [
        write("/myfs/tmp", "n", 0, 25000),
        ("r5rename /myfs/tmp /myfs/doc all 0", False), *LOG, crash.mark("new"),
        write("/myfs/tmp", "p", 0, 8000),
        ("r5contents late /myfs/tmp q 8000 9000", False),
        ("r5rename /myfs/tmp /myfs/doc all 0", False), *LOG,
        SAVE, *LOG, crash.mark("late"),
        # the start is written last, when the size is on the disk already
        write("/myfs/tmp", "i", 0, 25000), SAVE,
        write("/myfs/tmp", "h", 0, 100),
        write("/myfs/tmp A", "z", 0, 30000),
        ("r5rename /myfs/tmp /myfs/doc all 0", False), *LOG,
        crash.mark("filled"),
    ], ["/myfs/doc", "/myfs/doc A"], judge)
    if not {old, new, late, filled} <= seen_states:
        problems.append("not every state was seen")
    return problems


class Sessions:
    """What needs no power cut: a volume, and sessions of bfs_shell with it."""

    def __init__(self, crash, name: str):
        self.crash = crash
        self.work = crash.work
        self.name = name
        self.problems, _ = self.session("prepare", BEFORE)

    def session(self, name: str, commands: list,
            statuses: dict | None = None) -> tuple[list[str], str]:
        env = dict(self.crash.env)
        env.pop("R5_WRITE_RECORD", None)
        problems, output = self.crash.host.fssh_session(self.crash.binary,
            self.work, env, name, [*commands, ("quit", False)],
            statuses=statuses)
        return [f"{name}: {problem}" for problem in problems], output

    def read(self, path: str, name: str):
        path, _, attribute = path.partition(" ")
        return (f"r5read {path} {attribute or '-'} {name}", False)

    def contents(self, name: str) -> bytes:
        return (self.work / name).read_bytes()

    def check(self, *more) -> str:
        """Another mount: what is on the disk."""
        problems, output = self.session("check", [*more, ("checkfs", False)])
        self.problems += problems + self.crash.host.checkfs_damage(output, 1)
        if re.search(r"missing from index|name a node that is gone", output):
            self.problems.append("an index is not right")
        return output


def cannot_write(crash) -> list[str]:
    """A page can never be written: sync, rename and unmount end, nothing says
    that all is well, and the disk has a shorter file."""
    test = Sessions(crash, "cannot write")
    problems, output = test.session("fail", [HOLD,
        write("/myfs/doc", "n", 20000, 9000), write("/myfs/bad", "b", 0, 30000),
        ("r5contents fail /myfs/bad", False),
        write("/myfs/tmp", "t", 0, 30000), ("r5contents fail /myfs/tmp", False),
        ("sync", True), ("r5fsync /myfs/bad", True),
        ("mv /myfs/tmp /myfs/doc", False),
        test.read("/myfs/doc", "seen.bin"), ("r5saver /myfs", True),
        write("/myfs/good", "g", 0, 30000)])
    test.problems += problems
    if test.contents("seen.bin") != b"t" * 30000:
        test.problems.append("a program does not see the new contents")
    if "gets the name of another file" not in output:
        test.problems.append("the log does not name the renamed file")
    if "2 files of volume" not in output \
            or "are shorter on the disk than in memory" not in output:
        test.problems.append("the log does not count the files")
    if not re.search(r"2 files of volume .* are shorter than programs made them",
            output):
        test.problems.append("the unmount does not count the files")
    test.check(*(test.read(f"/myfs/{name}", f"{name}.bin")
        for name in ("bad", "doc", "good")))
    for name, letter in (("bad", b"b"), ("doc", b"t")):
        test.problems += start_of(name, test.contents(f"{name}.bin"),
            letter * 30000)
    test.problems += bfs_log.only("good", test.contents("good.bin"),
        b"g" * 30000)

    # It can be written after all.
    problems, _ = test.session("later", [HOLD,
        write("/myfs/bad", "c", 0, 30000), ("r5contents fail /myfs/bad", False),
        ("sync", True), ("r5contents fail", False), ("sync", False)])
    test.problems += problems
    test.check(test.read("/myfs/bad", "bad.bin"))
    return test.problems + bfs_log.only("bad", test.contents("bad.bin"),
        b"c" * 30000)


def out_of_memory(crash) -> list[str]:
    """The files leave the memory before their sizes are saved, and come back.
    An unmount without a sync saves the rest."""
    test = Sessions(crash, "out of memory")
    names = [f"f{i}" for i in range(60)]
    problems, output = test.session("leave", [HOLD,
        *(write(f"/myfs/{name}", "n", 0, 5000 + i)
            for i, name in enumerate(names)),
        *(test.read(f"/myfs/{name}", f"{name}.bin") for name in names),
        write("/myfs/f0", "m", 5000, 700), write("/myfs/f1 -cut", "c", 0, 100),
        ("rm /myfs/f2", False), ("r5size /myfs/f3 50 all 0", False),
        *LOG, ("query size>=0", False), ("checkfs", False)])
    if re.search(r"missing from index|name a node that is gone", output):
        test.problems.append("checkfs calls a file wrong that is only in memory")
    test.problems += problems
    for i, name in enumerate(names):
        test.problems += bfs_log.only(name, test.contents(f"{name}.bin"),
            b"n" * (5000 + i))
    wanted = {name: b"n" * (5000 + i) for i, name in enumerate(names)
        if name != "f2"}
    wanted |= {"f0": b"n" * 5000 + b"m" * 700, "f1": b"c" * 100,
        "f3": b"n" * 50}
    output = test.check(*(test.read(f"/myfs/{name}", f"{name}.bin")
        for name in wanted), ("query size==5059", False),
        ("query size==5700", False))
    for name, contents in wanted.items():
        test.problems += bfs_log.only(name, test.contents(f"{name}.bin"),
            contents)
    if not {"/myfs/f59", "/myfs/f0"} <= set(re.findall(r"/myfs/f\d+$", output,
            re.M)):
        test.problems.append("a search for the sizes does not find the files")
    return test.problems


def many_failures(crash) -> list[str]:
    """The disk is gone: nothing is tried for ever. A smaller volume waits for
    the contents, too."""
    test = Sessions(crash, "many failures")
    names = [f"f{i}" for i in range(12)]
    problems, output = test.session("many", [HOLD,
        *(command for name in names for command in (
            write(f"/myfs/{name}", "n", 0, 5000),
            (f"r5contents fail /myfs/{name}", False))),
        ("r5shrink /myfs 30720000", True),
        ("sync", True), ("r5contents fail", False),
        ("r5shrink /myfs 30720000", False),
        *(test.read(f"/myfs/{name}", f"{name}.bin") for name in names)])
    test.problems += problems
    if len(re.findall("12 files of volume .* shorter on the disk", output)) != 2:
        test.problems.append("the log does not count the files")
    test.check(*(test.read(f"/myfs/{name}", f"{name}.bin") for name in names))
    for name in names:
        test.problems += bfs_log.only(name, test.contents(f"{name}.bin"),
            b"n" * 5000)
    return test.problems


def reading(crash) -> list[str]:
    """Another program reads a file while it gets longer: zeros, or the new
    contents. A page that is on the disk already is read from there."""
    test = Sessions(crash, "reading")
    for number, commands in enumerate((
            [write("/myfs/new", "n", 0, 100), write("/myfs/new", "n", 100,
                2500000)],
            [write("/myfs/new", "n", 0, 5000), write("/myfs/new", "n", 700000,
                5000)],
            [write("/myfs/new", "n", 0, 5000),
                ("r5size /myfs/new 400000 all 0", False)])):
        problems, output = test.session(f"peek {number}", [HOLD, commands[0],
            ("r5contents peek /myfs/new", False), *commands[1:],
            ("r5contents peeked Z", False), ("rm /myfs/new", False)])
        test.problems += problems
        if "and saw" not in output:
            test.problems.append(f"peek {number}: nothing was read")
    test.check()
    return test.problems


def taken_back(crash) -> list[str]:
    """A change that is taken back has cut a file whose size was not saved."""
    test = Sessions(crash, "taken back")
    problems, _ = test.session("take back", [HOLD, ("mkdir /myfs/d", False),
        write("/myfs/d/a", "a", 0, 30000), write("/myfs/d/b", "b", 0, 3000),
        ("r5takeback /myfs/d a b 9000", True),
        test.read("/myfs/d/a", "a.bin"), test.read("/myfs/d/b", "b.bin"),
        write("/myfs/d/a", "e", 30000, 5000), ("sync", False)])
    test.problems += problems
    # (what was cut cannot come back)
    test.problems += bfs_log.only("a", test.contents("a.bin"), b"")
    test.problems += bfs_log.only("b", test.contents("b.bin"), b"b" * 3000)
    test.check(test.read("/myfs/d/a", "a.bin"))
    test.problems += bfs_log.only("a", test.contents("a.bin"),
        bytes(30000) + b"e" * 5000)

    # The size is not more than what the disk will have.
    problems, _ = test.session("the size", [HOLD, ("mkdir /myfs/e", False),
        write("/myfs/e/a", "a", 0, 5000), ("r5fsync /myfs/e/a", False),
        write("/myfs/e/a", "b", 5000, 10000), write("/myfs/e/b", "b", 0, 3000),
        ("r5takeback /myfs/e a b 9000", True), test.read("/myfs/e/a", "a.bin")])
    before = test.contents("a.bin")
    test.check(test.read("/myfs/e/a", "a.bin"))
    return test.problems + problems + bfs_log.only("a before", before,
        b"a" * 5000) + bfs_log.only("a after", test.contents("a.bin"), before)


def others_meanwhile(crash) -> list[str]:
    """While the sizes are saved, a file gets fsync() and more contents, and many
    new files are made."""
    test = Sessions(crash, "others meanwhile")
    problems, output = test.session("fsync", [HOLD,
        write("/myfs/doc", "p", 20000, 5000), write("/myfs/first", "f", 0, 5000),
        ("r5contents during /myfs/first r5fsync /myfs/doc", False),
        ("r5contents during /myfs/doc r5write /myfs/doc - q 25000 5000 all 0",
            False),
        ("r5contents during /myfs/doc r5write /myfs/doc - r 30000 5000 all 0",
            False), SAVE, *LOG, ("r5contents stop /myfs/log", None)])
    problems = [problem for problem in problems if "r5contents stop" not in problem]
    if output.count("during a write: 0") != 3:
        test.problems.append("not all of it was done during a write")
    if "the next time is in 3 s" not in output:
        test.problems.append("what was written meanwhile has to wait longer")
    test.check(test.read("/myfs/doc", "doc.bin"))
    whole = b"o" * 20000 + b"p" * 5000 + b"q" * 5000 + b"r" * 5000
    contents = test.contents("doc.bin")
    test.problems += problems + start_of("doc", contents, whole)
    if len(contents) < 30000:
        test.problems.append(f"the sync skipped the file: {len(contents)} bytes")

    problems, _ = test.session("many", [HOLD, ("mkdir /myfs/m", False),
        ("r5contents many /myfs/m 150", False)])
    if problems:
        return test.problems + problems
    numbers = range(1, 301)
    test.check(*(test.read(f"/myfs/m/{i}", f"m{i}.bin") for i in numbers))
    for i in numbers:
        test.problems += bfs_log.only(f"m/{i}", test.contents(f"m{i}.bin"),
            b"m" * (100 + i % 100))
    return test.problems + problems


def cut_attribute(crash) -> list[str]:
    """A large attribute is opened with O_TRUNC, and gets another value: the old
    one is not in the index any more."""
    test = Sessions(crash, "cut attribute")
    ask = [(f"query R5:key=={letter}*", False) for letter in "abc"]
    problems, output = test.session("cut", [("mkindex R5:key", False),
        write("/myfs/doc R5:key", "a", 0, 3000),
        write("/myfs/doc -cut:R5:key", "b", 0, 3000), *ask,
        write("/myfs/doc -new:R5:key", "c", 0, 3000), *ask])
    if len(re.findall(r"^  /myfs/doc$", output, re.M)) != 2:
        test.problems.append("a search finds an old value")
    test.check()
    test.problems += problems

    # A longer value that stops halfway, and then the whole change is taken back:
    # the attribute is as long as what it has.
    prepare = [HOLD, write("/myfs/short R5:key", "a", 0, 3000), ("sync", False)]
    for skip in range(200):
        statuses: dict = {}
        change = "r5write /myfs/short R5:key b 0 20000 short 9000"
        problems, output = test.session(f"half a value {skip}", [*prepare,
            (f"r5noblock {skip} memory", False), (change, None),
            ("r5noblock used", None),
            ("r5say read", False), test.read("/myfs/short R5:key", "short.bin"),
            write("/myfs/short R5:key", "d", 0, 100), ("sync", False),
            test.read("/myfs/short R5:key", "after.bin")], statuses)
        if statuses["r5noblock used"] != 0:
            break
        test.problems += problems
        size = len(test.contents("short.bin"))
        if size not in (3000, 9000):
            test.problems.append(f"half a value {skip}: {size} bytes")
    return test.problems


def attribute_unreadable(crash) -> list[str]:
    """A large attribute cannot be opened before a rename: the rename goes on,
    and the log says that its contents may not be on the disk."""
    test = Sessions(crash, "attribute unreadable")
    problems, _ = test.session("prepare", [
        write("/myfs/doc R5:large", "a", 0, 9000),
        write("/myfs/old", "x", 0, 100), ("sync", False)])
    data = (test.work / "volume.img").read_bytes()
    # Its inode is the only one with that size. (The log has a copy of it.)
    shift = struct.unpack_from("<i", data, 512 + 76)[0]
    size = struct.unpack_from("<I", data, 512 + 40)[0]
    block = next(at // size for at in range(0, len(data), size)
        if data[at:at + 4] == b"\xd9\x0a\xbe\x3b"
        and struct.unpack_from("<q", data, at + 72 + 136)[0] == 9000
        and at // size == (struct.unpack_from("<i", data, at + 4)[0] << shift)
            + struct.unpack_from("<H", data, at + 8)[0])
    more, output = test.session("rename", [(f"r5noread at {block}", False),
        ("mv -f /myfs/doc /myfs/old", False), ("r5noread used", False),
        test.read("/myfs/old R5:large", "large.bin")])
    if output.count("gets the name of another file") != 1:
        more.append("the log does not say it once")
    test.check()
    return test.problems + problems + more \
        + bfs_log.only("large", test.contents("large.bin"), b"a" * 9000)


TESTS = (("a file gets longer", longer), ("a file is cut", cut),
    ("a file replaces another", renamed),
    ("the last writes of a shutdown", shutdown),
    ("the date is not lost", dates),
    ("the size is told at the close", told),
    ("a page that cannot be written", cannot_write),
    ("files leave the memory", out_of_memory),
    ("a disk that is gone", many_failures),
    ("reading while it gets longer", reading),
    ("a change is taken back", taken_back),
    ("others are busy meanwhile", others_meanwhile),
    ("an attribute is cut", cut_attribute),
    ("an attribute that cannot be read", attribute_unreadable))


def run(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        result) -> None:
    small = work / "log" / "small.img"
    work = work / "sizes"
    host.clean(work)
    work.mkdir()
    (work / "small.img").write_bytes(small.read_bytes())
    for name, test in TESTS:
        name = f"no old contents, {name}"
        print(f"== bfs: {name}")
        problems = test(bfs_log.Crash(host, binary, work, env, name))
        if problems:
            print("   " + "\n   ".join(problems[:20]))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:6]),
                "look at Inode::MakeSizeSafe(); the logs are in "
                "generated/quality/bfs/run/sizes")
        else:
            result.passed.append(f"bfs: {name}")
