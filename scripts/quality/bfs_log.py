# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""What BFS leaves on the disk when the computer stops at any write, for
host-tests.py.

bfs_shell writes down every write to the volume (bfs-write-faults.cpp). Each
start of that list, put on a copy of the volume from before, is a disk after a
power cut at that point. A drive can also keep writes in its cache, and write
them in any order, until it is told to flush it. So there are disks as well that
have only some of the writes since the last flush. Every one of them is mounted,
which replays the log, then checkfs looks at it and all files are read back."""

import concurrent.futures
import itertools
import os
import pathlib
import random
import re
import shutil
import struct
import subprocess

# 16384 blocks. A volume this small gets a log of 512 blocks, and a batch of
# transactions is written to it when it has more than 250.
VOLUME_SIZE = 32 * 1024 * 1024
BLOCK_SIZE = 2048
# At most so many stops are tried per test, evenly spread, besides the ones
# after a command. The same for the ones with a drive that has a cache.
STOPS = 90
SUPER_BLOCK = 512


class Crash:
    """One test: commands, and what has to be on the disk at every stop."""

    def __init__(self, host, binary, work: pathlib.Path, env: dict, name: str):
        self.host = host
        self.binary = binary
        self.name = name
        self.work = work / re.sub(r"\W+", "-", name)
        host.clean(self.work)
        self.work.mkdir()
        shutil.copy2(work / "small.img", self.work / "volume.img")
        self.record = self.work / "record.bin"
        self.env = dict(env)
        self.env["R5_WRITE_RECORD"] = str(self.record)
        # label -> number of bytes in the record at that time
        self.marks: list[tuple[str, int]] = []
        # A file is removed in two transactions, first its name and then its
        # blocks. Stopped in between, they stay in use until the next checkfs.
        self.removes_files = False
        # The size and the date of each file have to be in the indices, too.
        self.exact_indices = False
        # After each stop these files are removed, and all of their blocks are free.
        self.remove_after: list[str] = []

    def start(self) -> None:
        """From here on the writes are written down."""
        shutil.copy2(self.work / "volume.img", self.work / "before.img")
        self.record.write_bytes(b"")

    def mark(self, label: str):
        return (lambda: self.marks.append((label, self.record.stat().st_size)),
            None)

    def run(self, before: list, commands: list, files: list[str], judge,
            since: str = "") -> list[str]:
        """judge(done, seen) gets the labels of the marks that were passed, and
        what is on the disk: path -> contents, None when it is not there,
        and folder -> {name: permissions}. It returns what is wrong. With since,
        only stops after that mark are tried."""
        problems, output = self.host.fssh_session(self.binary, self.work,
            self.env, "commands", [*before, ("sync", False), (self.start, None),
                *commands, ("quit", False)])
        if problems:
            # What is on the disk is looked at all the same: it says more.
            print(output[-3000:])

        data = self.record.read_bytes()
        writes = []
        flushes = [0]
        # after so many writes, and the same with the flush after them
        offsets = [0]
        flushed_offsets = [0]
        at = 0
        while at < len(data):
            pos, size = struct.unpack_from("<qq", data, at)
            at += 16
            if pos < 0:
                flushes.append(len(writes))
                flushed_offsets[-1] = at
                continue
            # The power can go in the middle of a write, after any block.
            while size > 0:
                length = min(size, BLOCK_SIZE)
                writes.append((pos, data[at:at + length]))
                pos += length
                at += length
                size -= length
                offsets.append(at)
                flushed_offsets.append(at)

        stops = {round(i * len(writes) / STOPS) for i in range(STOPS + 1)}
        stops |= {next(i for i, offset in enumerate(flushed_offsets)
            if offset >= size) for _, size in self.marks}
        disks = [(stop, "all", range(stop), flushed_offsets[stop])
            for stop in sorted(stops)]
        # The worst that a cache can do: the superblock is on the disk, and what
        # was written before it is not.
        supers = [i + 1 for i, (pos, _) in enumerate(writes)
            if pos == SUPER_BLOCK]
        chance = random.Random(self.name)
        for stop in supers[::len(supers) // STOPS + 1]:
            disks.append((stop, "last", [*self._flushed(stop, flushes),
                stop - 1], offsets[stop]))
        for stop in sorted(stops - {0}):
            flushed = self._flushed(stop, flushes)
            disks.append((stop, "some", [*flushed, *(i for i in
                range(len(flushed), stop) if chance.random() < 0.5)],
                offsets[stop]))
        first = dict(self.marks).get(since, 0)
        disks = [disk for disk in disks if disk[3] >= first]
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 2) as pool:
            found = list(pool.map(
                lambda disk: self._stop(disk[0], disk[1],
                    [writes[i] for i in disk[2]], disk[3], files, judge),
                disks))
        bad = [problem for problem in found if problem]
        print(f"   {len(disks)} disks from {len(writes)} writes and "
            f"{len(flushes) - 1} flushes, {len(bad)} bad")
        return bad[:4] + problems

    @staticmethod
    def _flushed(stop: int, flushes: list[int]) -> range:
        """What is on the disk for sure after so many writes, just before the
        flush that may come next."""
        return range(max((flush for flush in flushes if flush < stop),
            default=0))

    def _stop(self, stop: int, kind: str, writes: list, offset: int,
            files: list[str], judge) -> str:
        work = self.work / f"stop{stop}-{kind}"
        work.mkdir()
        image = work / "volume.img"
        shutil.copy2(self.work / "before.img", image)
        with open(image, "r+b") as file:
            for pos, data in writes:
                file.seek(pos)
                file.write(data)

        env = dict(self.env)
        del env["R5_WRITE_RECORD"]
        commands = []
        for number, path in enumerate(files):
            path, _, attribute = path.partition(" ")
            commands.append((f"ls {path}" if path.endswith("/")
                else f"r5read {path} {attribute or '-'} {number}.bin", None))
        statuses: dict = {}
        if self.remove_after:
            # (before anything else gives back what a file has too many)
            shutil.copy2(image, work / "remove.img")
        problems, output = self.host.fssh_session(self.binary, work, env,
            "check", [*commands, ("checkfs", False), ("quit", False)],
            statuses=statuses)
        problems += [problem for problem in self.host.checkfs_damage(output, 1)
            if not self.removes_files or "could be freed" not in problem]
        if self.exact_indices and re.search(
                r"missing from index|name a node that is gone", output):
            problems.append("an index has another size or date than a file")
        if self.remove_after:
            more, output_after = self.host.fssh_session(self.binary, work, env,
                "remove", [*((f"rm {path}", None) for path in self.remove_after),
                    ("sync", False), ("checkfs", False), ("quit", False)],
                "remove.img")
            (work / "remove.img").unlink()
            problems += [f"after rm: {problem}" for problem in more
                + self.host.checkfs_damage(output_after, 1)]
            if self.exact_indices and re.search(
                    r"missing from index|name a node that is gone",
                    output_after):
                problems.append("after rm: an index still has a file")
        seen: dict = {}
        for number, path in enumerate(files):
            if statuses.get(commands[number][0]) != 0:
                seen[path] = None
            elif path.endswith("/"):
                seen[path] = {name: mode for mode, name in re.findall(
                    r"^[-dl](\S{9}).* (\S+)$", output, re.MULTILINE)}
            else:
                seen[path] = (work / f"{number}.bin").read_bytes()
        done = {label for label, size in self.marks if size <= offset}
        problems += judge(done, seen)
        if not problems:
            shutil.rmtree(work)
            return ""
        image.unlink()
        return f"stop {stop}, {kind} writes: " + ", ".join(problems[:4])


def only(path: str, contents: bytes | None, *allowed: bytes | None) \
        -> list[str]:
    if any(contents == want for want in allowed):
        return []
    if contents is None:
        return [f"{path} is gone"]
    letters = {chr(letter): contents.count(letter) for letter in set(contents)}
    return [f"{path} has {len(contents)} bytes: {letters}"]


def write(path: str, letter: str, pos: int, length: int):
    return (f"r5write {path} - {letter} {pos} {length} all 0", False)


def split_changes(crash: Crash) -> list[str]:
    """The same with files that exist, some of which are in both."""
    names = [f"a{i}" for i in range(500)]
    states = set()

    def judge(done, seen):
        modes = seen["/myfs/d/"] or {}
        new = sum(modes.get(name) == "r--------" for name in names)
        states.add((list(modes.values()).count("rwx------"), new))
        if 0 < new < len(names) or ("all" in done and new == 0):
            return [f"{new} of the {len(names)} files of one transaction"]
        return []

    problems = crash.run([("mkdir /myfs/d", False),
            (f"r5batch /myfs/d a {len(names) // 2}", False), ("sync", False),
            (f"r5batch /myfs/d a {len(names)} {len(names) // 2}", False),
            ("r5batch /myfs/d b 50", False)],
        [(f"chmod 700 /myfs/d/{name}{i}", False) for i in range(50)
            for name in "ab"]
        + [(f"r5chmods /myfs/d a {len(names)}", False), ("sync", False),
            crash.mark("all")],
        ["/myfs/d/"], judge)
    if not problems and (100, 0) not in states:
        problems = [f"the batch was not split: {sorted(states)}"]
    return problems


def split(crash: Crash) -> list[str]:
    """A batch that does not fit in the log with the transaction after it: the
    log gets the batch alone, without a change of that transaction."""
    batch = {f"a{i}" for i in range(100)}
    large = {f"b{i}" for i in range(400)}
    states = set()

    def judge(done, seen):
        names = set(seen["/myfs/d/"] or {})
        found = names & (batch | large)
        states.add((len(found & batch), len(found & large)))
        if found & large and found != batch | large:
            return [f"{len(found & large)} of the {len(large)} files of one "
                f"transaction, and {len(found & batch)} before it"]
        if "all" in done and found != batch | large:
            return ["files are gone after a sync"]
        return []

    problems = crash.run([("mkdir /myfs/d", False)],
        [(f"touch /myfs/d/a{i}", False) for i in range(len(batch))]
        + [(f"r5batch /myfs/d b {len(large)}", False), ("sync", False),
            crash.mark("all")],
        ["/myfs/d/"], judge)
    if not problems and (len(batch), 0) not in states:
        problems = [f"the batch was not split: {sorted(states)}"]
    return problems


def around(crash: Crash) -> list[str]:
    """Transactions of half the log, one after the other. Each needs the place
    of an older one, whose blocks are not flushed by a sync."""
    names = [f"a{i}" for i in range(200)]
    modes = [f"{mode:03o}" for mode in range(0o400, 0o412)]
    seen_modes = set()

    def judge(done, seen):
        found = seen["/myfs/d/"] or {}
        states = {found.get(name) for name in names}
        seen_modes.update(states)
        if len(states) != 1:
            return [f"the files have {len(states)} different permissions"]
        if "all" in done and states != {"r----x--x"}:
            return [f"after a sync the permissions are {states}"]
        return []

    problems = crash.run([("mkdir /myfs/d", False),
            (f"r5batch /myfs/d a {len(names)}", False)],
        # (fsync() writes the log, but not the blocks)
        [(command, False) for mode in modes for command in
            (f"r5chmods /myfs/d a {len(names)} {mode}", "r5fsync /myfs/d/a0")]
        + [("sync", False), crash.mark("all")],
        ["/myfs/d/"], judge)
    if not problems and len(seen_modes) < len(modes) // 2:
        problems = [f"only {len(seen_modes)} of the changes were seen"]
    return problems


def fsync(crash: Crash) -> list[str]:
    """After fsync() the file is there, with its size, blocks and name."""
    steps = {
        "new": ("/myfs/new", [b"n" * 30000]),
        "longer, fdatasync": ("/myfs/new", [b"n" * 30000 + b"m" * 9000]),
        "folder": ("/myfs/f/new", [b"o" * 100]),
        "renamed": ("/myfs/f/other", [b"o" * 100]),
        "shorter": ("/myfs/new", [b"n" * 50]),
    }

    def judge(done, seen):
        problems = []
        for label, (path, contents) in steps.items():
            if label not in done:
                continue
            later = [want for name, (other, wants) in steps.items()
                if other == path and list(steps).index(name)
                    > list(steps).index(label) for want in wants]
            if label == "folder" and "/myfs/f/other" in seen \
                    and seen["/myfs/f/other"] == contents[0]:
                continue
            problems += [f"after fsync() ({label}): {problem}" for problem in
                only(path, seen[path], *contents, *later)]
        return problems

    return crash.run([], [
        write("/myfs/new", "n", 0, 30000),
        ("r5fsync /myfs/new", False), crash.mark("new"),
        write("/myfs/new", "m", 30000, 9000),
        ("r5fdatasync /myfs/new", False), crash.mark("longer, fdatasync"),
        ("mkdir /myfs/f", False), write("/myfs/f/new", "o", 0, 100),
        ("r5fsync /myfs/f/new", False), crash.mark("folder"),
        ("r5rename /myfs/f/new /myfs/f/other all 0", False),
        ("r5fsync /myfs/f/other", False), crash.mark("renamed"),
        ("r5size /myfs/new 50 all 0", False),
        ("r5fsync /myfs/new", False), crash.mark("shorter"),
    ], ["/myfs/new", "/myfs/f/new", "/myfs/f/other"], judge)


def freed(crash: Crash) -> list[str]:
    """A nearly full volume: every file gets the blocks of the one that was
    removed just before. A crash can bring that one back."""
    letters = "abcd"
    crash.removes_files = True

    def judge(done, seen):
        problems = []
        for index, letter in enumerate(letters):
            contents = seen[f"/myfs/{letter}"]
            if contents is None:
                continue
            # (it can have old contents where its own were not written yet)
            later = [other for other in letters[index + 1:]
                if other.encode() in contents]
            if later:
                problems.append(f"{letter} is back, with contents of {later}")
        if "all" in done:
            problems += only("/myfs/d", seen["/myfs/d"],
                b"d" * len(seen["/myfs/d"] or b"?"))
            if len(seen["/myfs/d"] or b"") < 2000 * BLOCK_SIZE:
                problems.append("d is too short")
        return problems

    commands = []
    for old, new in itertools.pairwise(letters):
        commands += [(f"rm /myfs/{old}", False),
            (f"r5fill /myfs/{new} {new} 300", False)]
    return crash.run([("r5fill /myfs/fill x 2500", False),
            ("r5fill /myfs/a a 300", False)],
        [*commands, ("sync", False), crash.mark("all")],
        [f"/myfs/{letter}" for letter in letters], judge)


def freed_metadata(crash: Crash) -> list[str]:
    """The log has the inodes of files that are removed, and a new file gets
    their blocks: replaying the log must not write over its contents."""
    count = 400
    crash.removes_files = True

    def judge(done, seen):
        if "file" in done:
            return only("/myfs/new", seen["/myfs/new"],
                b"n" * len(seen["/myfs/new"] or b"?"))
        return []

    return crash.run([("mkdir /myfs/d", False),
            ("r5fill /myfs/fill x 1200", False),
            (f"r5batch /myfs/d a {count}", False),
            ("r5fill /myfs/fill2 x 100", False)],
        [(f"r5chmods /myfs/d a {count // 2}", False),
            ("r5fsync /myfs/d/a0", False),
            *((f"rm /myfs/d/a{i}", False) for i in range(count)),
            ("r5fsync /myfs/d", False),
            ("r5fill /myfs/new n 80", False), ("r5fsync /myfs/new", False),
            crash.mark("file")],
        ["/myfs/new"], judge)


def reused(crash: Crash, grows_in_split: bool) -> list[str]:
    """Files are removed from a full volume, and another file gets their blocks,
    all in one batch. The batch is split. What the block cache still had for
    those blocks may not get over the file, now or when the log is replayed."""
    large = b"x" * (90 * BLOCK_SIZE)

    def judge(done, seen):
        return only("/myfs/d/large", seen["/myfs/d/large"], large)

    if grows_in_split:
        changes = [(f"r5growchmods /myfs/d b 400 large {len(large)}", False)]
    else:
        # Nothing may change between the split and fsync(): that would hide it.
        changes = [write("/myfs/d/large", "x", 0, len(large)),
            ("r5chmods /myfs/d b 400", False)]
    return crash.run([
            ("mkdir /myfs/d", False), ("touch /myfs/d/large", False),
            ("r5batch /myfs/d b 200", False), ("sync", False),
            ("r5batch /myfs/d b 400 200", False), ("sync", False),
            ("mkdir /myfs/old", False), ("r5batch /myfs/old o 100", False),
            ("sync", False), ("r5full /myfs/fill", False)],
        [(f"rm /myfs/old/o{i}", False) for i in range(100)] + changes + [
            ("r5fsync /myfs/d/large", False), crash.mark("fsync"),
            ("sync", False), crash.mark("all")],
        ["/myfs/d/large"], judge, "fsync")


def reused_in_split(crash: Crash) -> list[str]:
    return reused(crash, True)


def reused_before_split(crash: Crash) -> list[str]:
    return reused(crash, False)


def full(crash: Crash) -> list[str]:
    """Only the blocks of files that were just removed are left. A change needs
    them, so the log is written in the middle of it, and then there is not
    enough: all of it is taken back."""
    crash.removes_files = True
    grown = b"g" * (30 * BLOCK_SIZE)
    attribute = b"t" * (20 * BLOCK_SIZE)
    kept = b"k" * (50 * BLOCK_SIZE)

    def judge(done, seen):
        problems = []
        if "grown" in done:
            problems += only("/myfs/d/grow", seen["/myfs/d/grow"], grown)
        problems += only("/myfs/d/kept", seen["/myfs/d/kept"], kept)
        if "all" in done:
            problems += only("the attribute", seen["/myfs/d/touched text"],
                attribute)
        return problems

    def remove(first: int, end: int):
        # every second one, so that no two free blocks are next to each other
        return [(f"rm /myfs/old/o{i}", False) for i in range(first, end, 2)]

    return crash.run([
            ("mkdir /myfs/d", False), ("touch /myfs/d/grow", False),
            ("touch /myfs/d/touched", False), ("mkdir /myfs/old", False),
            write("/myfs/d/kept", "k", 0, len(kept)),
            ("r5batch /myfs/old o 200", False), ("sync", False),
            ("r5full /myfs/fill", False)],
        [*remove(0, 200), ("r5free /myfs", False),
            # there are 100 blocks, but it needs one more for the list of them
            (f"r5size /myfs/d/grow {100 * BLOCK_SIZE} all 0", True),
            ("r5free /myfs same", False),
            # The same with a change that frees blocks as well: once without
            # enough space, and once with it.
            ("sync", False), ("r5full /myfs/fill1", False), *remove(1, 100),
            ("r5free /myfs", False),
            (f"r5takeback /myfs/d kept grow {90 * BLOCK_SIZE}", True),
            ("r5free /myfs same", False),
            ("chmod 600 /myfs/d/touched", None),
            (f"r5takeback /myfs/d kept grow {40 * BLOCK_SIZE}", True),
            ("r5free /myfs same", False),
            write("/myfs/d/grow", "g", 0, len(grown)),
            ("r5fsync /myfs/d/grow", False), crash.mark("grown"),
            ("r5full /myfs/fill2", False), ("r5free /myfs 0", False),
            ("sync", False), *remove(101, 200),
            (f"ln -s {'long/' * 60} /myfs/d/link", False),
            (f"r5write /myfs/d/touched text t 0 {len(attribute)} all 0", False),
            ("sync", False), crash.mark("all")],
        ["/myfs/d/grow", "/myfs/d/kept", "/myfs/d/touched text"], judge)


def largest(crash: Crash) -> list[str]:
    """Changes of about the size of the log, each split off from a small one. One
    that is accepted has to fit in the log, or nothing is written after it."""
    counts = range(500, 512)
    commands = [("mkdir /myfs/d", False), ("r5batch /myfs/d a 300", False),
        ("sync", False), ("r5batch /myfs/d a 512 300", False), ("sync", False)]
    for number in counts:
        commands += [(f"touch /myfs/e{number}", False),
            (f"r5chmods /myfs/d a {number} {0o400 + number % 2:03o}", None),
            ("sync", False)]
    statuses: dict = {}
    problems, output = crash.host.fssh_session(crash.binary, crash.work,
        crash.env, "commands", [*commands, ("checkfs", False), ("quit", False)],
        statuses=statuses)
    problems += crash.host.checkfs_damage(output, 1)
    if "couldn't sync" in output:
        problems.append("a change was accepted and could not be written")
    done = [number for number, (command, _) in zip(counts, commands[6::3])
        if statuses.get(command) == 0]
    print(f"   {len(done)} of {len(counts)} changes were accepted")
    if not 0 < len(done) < len(counts):
        problems.append(f"{len(done)} of {len(counts)} changes were accepted")
    return problems


TESTS = (
    ("a change as large as the log", largest,
        "look at Journal::_TransactionSize()"),
    ("a batch that is split, with changed files", split_changes,
        "look at Journal::_WriteTransactionToLog() (#5862)"),
    ("a batch that is split", split,
        "look at Journal::_WriteTransactionToLog() and "
        "cache_detach_sub_transaction() (#5862)"),
    ("blocks used again in the change that is split off", reused_in_split,
        "look at cache_detach_sub_transaction()"),
    ("blocks used again before a split", reused_before_split,
        "look at cache_next_block_in_transaction()"),
    ("the log goes around", around,
        "look at Journal::_FlushDriveCache() and its callers"),
    ("fsync()", fsync,
        "look at bfs_fsync() and Journal::FlushLogForInode() (#5864)"),
    ("blocks of a removed file", freed,
        "look at HeldRuns in BlockAllocator.cpp (#5863)"),
    ("blocks that are still in the log", freed_metadata,
        "look at HeldRuns in BlockAllocator.cpp (#5863)"),
    ("a change that runs out of space", full,
        "look at BlockAllocator::TransactionAborted() and "
        "_WriteOutHeldBlocks()"),
)


def cache_split(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """The block cache alone: BFS holds the blocks that it frees, so it does not
    give one back any more that a waiting change has written. ext2 does."""
    work = work / f"cache-split-{binary.name}"
    work.mkdir()
    shutil.copy2(work.parent / "small.img", work / "volume.img")
    with open(work / "disk.img", "wb") as image:
        image.truncate(16 * BLOCK_SIZE)
    problems, _ = host.fssh_session(binary, work, env, "split",
        [("r5cachesplit disk.img", False), ("quit", False)])
    return problems


def shrink(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """Freed blocks that wait for the log, and then a smaller volume: the
    allocator is made anew."""
    work = work / "shrink"
    work.mkdir()
    shutil.copy2(work.parent / "small.img", work / "volume.img")
    kept = [f"/myfs/a{i}" for i in range(1, 40, 2)]
    commands = [
        *(write(f"/myfs/a{i}", "a", 0, 200000) for i in range(40)),
        *((f"rm /myfs/a{i}", False) for i in range(0, 40, 2)),
        (f"resizefs {VOLUME_SIZE * 3 // 4}", False),
        write("/myfs/new", "n", 0, 500000), ("rm /myfs/a1", False),
        ("quit", False)]
    problems, _ = host.fssh_session(binary, work, env, "shrink", commands)
    commands = [(f"r5read {path} - {number}.bin", False)
        for number, path in enumerate([*kept[1:], "/myfs/new"])]
    more, output = host.fssh_session(binary, work, env, "after",
        [*commands, ("checkfs", False), ("quit", False)])
    problems += more + host.checkfs_damage(output, 1)
    for number in range(len(commands)):
        file = work / f"{number}.bin"
        want = b"a" * 200000 if number < len(kept) - 1 else b"n" * 500000
        problems += only(file.name, file.read_bytes() if file.exists() else None,
            want)
    return problems


def moving(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """A smaller volume, with inodes behind the new end or with a log that has
    to move. The superblock cannot be written once: every time that it is."""
    work = work / "moving"
    work.mkdir()
    # The log is at another place, and smaller, in a volume of the usual size.
    with open(work / "log.img", "wb") as image:
        image.truncate(2 * VOLUME_SIZE)
    subprocess.run([str(binary), "--initialize", "log.img", "R5 test",
        f"block_size {BLOCK_SIZE}"], cwd=work, env=env, check=True,
        capture_output=True, timeout=host.BFS_TIMEOUT)
    shutil.copy2(work.parent / "small.img", work / "inodes.img")
    files = [("r5batch /myfs/t f 40", False),
        write("/myfs/t/f39", "z", 0, 9000), ("sync", False)]
    problems, _ = host.fssh_session(binary, work, env, "log", [
        ("mkdir /myfs/t", False), *files, ("quit", False)], "log.img")
    # The files go to the end, and then there is room at the start again.
    more, _ = host.fssh_session(binary, work, env, "inodes", [
        ("mkdir /myfs/t", False), ("r5fill /myfs/big b 200", False), *files,
        # a folder, a file in it, and its attribute with a folder of its own
        ("mkdir /myfs/t/folder", False),
        ("r5write /myfs/t/folder/in - i 0 5000 all 0", False),
        ("r5write /myfs/t/folder/in R5:data a 0 5000 all 0", False),
        ("rm /myfs/big", False), ("quit", False)], "inodes.img")
    problems += more
    if problems:
        return problems

    faults = work / "faults.txt"
    env = {**env, "R5_WRITE_FAULTS": str(faults)}

    inside = [("r5read /myfs/t/folder/in - in.bin", False),
        ("r5read /myfs/t/folder/in R5:data data.bin", False)]

    def smaller(name: str, image: str, commands: list) \
            -> tuple[list[str], str, dict]:
        shutil.copy2(work / image, work / "volume.img")
        faults.unlink(missing_ok=True)
        statuses = {}
        problems, output = host.fssh_session(binary, work, env, name,
            [*commands, ("quit", False)], statuses=statuses)
        more, after = host.fssh_session(binary, work, env, f"after {name}",
            [("r5read /myfs/t/f39 - last.bin", False), ("ls /myfs/t", False),
                *(inside if image == "inodes.img" else []),
                ("checkfs", False), ("quit", False)])
        more += only("f39", (work / "last.bin").read_bytes(), b"z" * 9000)
        if image == "inodes.img":
            more += only("in", (work / "in.bin").read_bytes(), b"i" * 5000)
            more += only("its attribute", (work / "data.bin").read_bytes(),
                b"a" * 5000)
        more += [f"f{i} is gone" for i in range(40)
            if not re.search(rf"\bf{i}\b", after)]
        # (blocks that nobody has are no damage after an error)
        more += [p for p in host.checkfs_damage(after, 1)
            if "could be freed" not in p]
        more += re.findall(r'index "\w+": \d+ entries .*|.*missing from .*'
            r"|.*invalid b\+tree.*", after)
        return [f"{name}: {p}" for p in problems + more], output, statuses

    # Another program fills the volume and deletes that again just before the
    # first inode is moved.
    size = VOLUME_SIZE * 3 // 4
    problems, output, _ = smaller("busy", "inodes.img",
        [(f"r5shrink /myfs {size} /myfs/other", False)])
    if "r5shrink: 44 inodes to move" not in output \
            or "a full volume: Success" not in output:
        problems.append("no inode was moved in a full volume")

    # A file that is open keeps working under its new number. When the volume
    # was unmounted, nobody has the old one anymore (#6132). It was written to
    # before, so the indices still have its old size and time: checkfs would
    # find those under the old number.
    more, _, _ = smaller("open file", "inodes.img", [
        ("r5hold /myfs/t/f38", False), ("r5hold - write", False),
        (f"r5shrink /myfs {size}", False),
        ("r5hold", False), ("r5read /myfs/t/f38 - held.bin", False), *inside])
    problems += more
    if (work / "held.bin").read_bytes() != b"h" * 6000:
        problems.append("a write to an open file went somewhere else")

    for image, size, last in (("inodes.img", size, "the new size"),
            ("log.img", VOLUME_SIZE, "the new place of the log")):
        shrink = f"r5shrink /myfs {size}"
        reasons = ""
        for number in range(1, 100):
            name = f"{image} superblock {number}"
            more, output, statuses = smaller(name, image, [
                (lambda: faults.write_text(f"error:{number} 512 1023\n"),
                    None), (shrink, None), (faults.unlink, None),
                ("mkdir /myfs/later", None)])
            problems += more
            if statuses.get(shrink) == 0:
                break
            reasons += output
            if statuses.get("mkdir /myfs/later") == 0:
                problems.append(f"{name}: the volume can still be changed")
        if f"{last} cannot be written" not in reasons:
            problems.append(f"{image}: {last} was never refused")
    return problems


def larger(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """A larger volume (#6102). The block bitmap or the log can need more room
    then. What is behind the log has to move for that: the root folder and the
    folder of the indices are the first ones there."""
    work = work / "larger"
    work.mkdir()
    problems = []
    mebibyte = 1024 * 1024
    contents = {"/myfs/t/f39": (b"z", 9000), "/myfs/t/folder/in": (b"i", 5000),
        "/myfs/before": (b"b", 700000), "/myfs/after": (b"n", 700000)}
    # (block size, old size, new size)
    for block_size, old, new, what in (
            (2048, 24, 30, "nothing has to move"),
            (2048, 24, 40, "one more block for the bitmap"),
            (2048, 24, 64, "a larger log"),
            (1024, 24, 200, "many more blocks for the bitmap"),
            (4096, 24, 300, "a larger bitmap and log"),
            (8192, 40, 700, "a larger bitmap and log"),
            # (the file has holes, and stays small)
            (1024, 20, 5000, "a bitmap that ends behind the old log")):
        name = f"{what}, {block_size}"
        image = work / "volume.img"
        with open(image, "wb") as file:
            file.truncate(old * mebibyte)
        subprocess.run([str(binary), "--initialize", image.name, "R5 test",
            f"block_size {block_size}"], cwd=work, env=env, check=True,
            capture_output=True, timeout=host.BFS_TIMEOUT)
        more, _ = host.fssh_session(binary, work, env, f"files {name}", [
            ("mkindex R5:data", False), write("/myfs/before", "b", 0, 700000),
            ("mkdir /myfs/t", False), ("r5batch /myfs/t f 40", False),
            write("/myfs/t/f39", "z", 0, 9000), ("mkdir /myfs/t/folder", False),
            ("r5write /myfs/t/folder/in - i 0 5000 all 0", False),
            ("r5write /myfs/t/folder/in R5:data a 0 5000 all 0", False),
            # Not in the index, but the file has it, and moves
            ("r5write /myfs/t/empty - e 0 10 all 0", False),
            ("r5write /myfs/t/empty R5:data - 0 0 all 0", False),
            ("quit", False)])
        # A dry run changes nothing.
        contents_before = image.read_bytes()
        dry, _ = host.fssh_session(binary, work, env, f"dry {name}", [
            (f"resizefs -n {old * mebibyte - block_size}", False),
            ("quit", False)])
        more += dry
        if image.read_bytes()[1024:] != contents_before[1024:]:
            more.append("the dry run changed the volume")
        # The disk has to be large enough. If not, nothing changes.
        resize = f"resizefs {new * mebibyte}"
        refused, _ = host.fssh_session(binary, work, env, f"disk {name}", [
            (resize, True), ("checkfs", False), ("quit", False)])
        with open(image, "r+b") as file:
            file.truncate(new * mebibyte)
        grown, _ = host.fssh_session(binary, work, env, name, [
            (resize, False), write("/myfs/after", "n", 0, 700000),
            ("query name==after", False), ("query size==700000", False),
            ("quit", False)])
        after, output = host.fssh_session(binary, work, env, f"after {name}", [
            *((f"r5read {path} - {number}.bin", False)
                for number, path in enumerate(contents)),
            ("r5read /myfs/t/folder/in R5:data data.bin", False),
            ("ls /myfs/t", False), ("query size==700000", False),
            ("query name==f*", False), ("query R5:data==a*", False),
            # up to the new end
            ("r5full /myfs/full", False), ("rm /myfs/full", False),
            ("sync", False), ("checkfs", False), ("quit", False)])
        more += refused + grown + after + host.checkfs_damage(output, 1)
        more += re.findall(r"node \d+ is missing from .*|.*invalid b\+tree.*"
            r"|.*was not reserved.*", output)
        for number, (path, (letter, size)) in enumerate(contents.items()):
            file = work / f"{number}.bin"
            more += only(path, file.read_bytes() if file.exists() else None,
                letter * size)
        found = [path for path in ("/myfs/before", "/myfs/after")
            if f"  {path}\n" in output]
        count = len(re.findall(r"^  /myfs/t/f\d+$", output, re.MULTILINE))
        if len(found) != 2 or count != 40 \
                or output.count("  /myfs/t/folder/in\n") != 1:
            more.append(f"the queries found {found} and {count} files")
        with open(image, "rb") as file:
            blocks = struct.unpack_from("<q", file.read(1024), 512 + 48)[0]
        if blocks != new * mebibyte // block_size:
            more.append(f"the volume has {blocks} blocks")
        problems += [f"{name}: {p}" for p in more]
    return problems


def larger_stopped(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """A volume does not get larger: the program ends at any write, something
    fails, or the volume is read-only. The volume stays as good as it was."""
    work = work / "stopped"
    work.mkdir()
    mebibyte = 1024 * 1024
    image = work / "volume.img"
    before = work / "before.img"
    faults = work / "faults.txt"
    record = work / "record.bin"
    env = {**env, "R5_WRITE_FAULTS": str(faults)}
    with open(image, "wb") as file:
        file.truncate(24 * mebibyte)
    subprocess.run([str(binary), "--initialize", image.name, "R5 test",
        f"block_size {BLOCK_SIZE}"], cwd=work, env=env, check=True,
        capture_output=True, timeout=host.BFS_TIMEOUT)
    problems, _ = host.fssh_session(binary, work, env, "files", [
        ("mkindex R5:data", False), ("mkdir /myfs/t", False),
        ("r5batch /myfs/t f 40", False), write("/myfs/t/f39", "z", 0, 9000),
        ("r5write /myfs/t/f39 R5:data a 0 100 all 0", False), ("quit", False)])
    with open(image, "r+b") as file:
        file.truncate(64 * mebibyte)
    shutil.copy2(image, before)
    resize = f"resizefs {64 * mebibyte}"
    # These get any block that is free, and need the folder of the indices.
    later = [("mkindex R5:later", None), ("r5batch /myfs/t g 60", None),
        ("r5full /myfs/full", None), ("rm /myfs/full", None)]

    def after(name: str, commands: list) -> list[str]:
        found, output = host.fssh_session(binary, work, env, f"after {name}", [
            *commands, ("r5read /myfs/t/f39 - last.bin", False),
            ("ls /myfs/t", False), ("query R5:data==a*", False),
            ("query name==f*", False), ("checkfs", False), ("quit", False)])
        found += only("f39", (work / "last.bin").read_bytes(), b"z" * 9000)
        found += [f"f{i} is gone" for i in range(40)
            if not re.search(rf"\bf{i}\n", output)]
        if len(re.findall(r"^  /myfs/t/f\d+$", output, re.MULTILINE)) != 41:
            found.append("the queries do not find every file")
        # (blocks that nobody has are no damage after an error)
        found += [p for p in host.checkfs_damage(output, 1)
            if "could be freed" not in p]
        found += re.findall(r'index "\w+": \d+ entries .*|.*missing from .*'
            r"|.*invalid b\+tree.*", output)
        return [f"{name}: {p}" for p in found]

    # The program ends at a write.
    record.write_bytes(b"")
    more, _ = host.fssh_session(binary, work, {**env,
        "R5_WRITE_RECORD": str(record)}, "record", [(resize, False),
        ("quit", False)])
    problems += more
    data = record.read_bytes()
    writes = []
    at = 0
    while at < len(data):
        pos, size = struct.unpack_from("<qq", data, at)
        at += 16
        if pos >= 0:
            writes.append((pos, data[at:at + size]))
            at += size
    supers = [number for number, (pos, _) in enumerate(writes)
        if pos == SUPER_BLOCK]
    stops = {round(number * len(writes) / 10) for number in range(11)}
    for number in supers:
        stops |= {number, number + 1}
    for stop in sorted(stops):
        shutil.copy2(before, image)
        with open(image, "r+b") as file:
            for pos, contents in writes[:stop]:
                file.seek(pos)
                file.write(contents)
        problems += after(f"write {stop} of {len(writes)}", later)
        # The next try works. (checkfs came first)
        more, _ = host.fssh_session(binary, work, env, f"again {stop}",
            [(resize, False), ("checkfs", False), ("quit", False)])
        problems += [f"again {stop}: {p}" for p in more]

    # The superblock cannot be written, or a transaction does not start. So many
    # indices make their folder larger, and that has to be the right one.
    indices = [(f"mkindex R5:later{number}", None) for number in range(60)]
    for what in ("superblock", "transaction"):
        for number in range(1, 200):
            name = f"{what} {number}"
            shutil.copy2(before, image)
            statuses: dict = {}
            if what == "superblock":
                fail = [(lambda number=number: faults.write_text(
                    f"error:{number} 512 1023\n"), None)]
                healed = [(lambda: faults.unlink(missing_ok=True), None)]
            else:
                fail = [(f"r5fail start {number - 1}", False)]
                healed = [("r5fail left", None)]
            more, _ = host.fssh_session(binary, work, env, name,
                [*fail, (resize, None), *healed, *indices, *later,
                    ("quit", False)], statuses=statuses)
            # An index that is there cannot be made again.
            gone, _ = host.fssh_session(binary, work, env, "indices", [
                *((command, True) for command, _ in indices
                    if statuses.get(command) == 0), ("quit", False)])
            more += gone
            faults.unlink(missing_ok=True)
            problems += [f"{name}: {p}" for p in more] + after(name, [])
            if statuses.get(resize) == 0:
                break
        if number < 4 or number == 199:
            problems.append(f"{what}: only {number} failures")

    # Blocks cannot be written back: the inodes of a few files at their new
    # place, or the bitmap once. When that comes out while the log moves, the
    # next try works at once: the blocks for the new log are free again.
    stopped = set()
    for number in range(100):
        name = f"block {number}"
        first, last = (2235, 2240) if number == 0 else (1, 2)
        kind = f"error:{number}" if number != 0 else "error"
        shutil.copy2(before, image)
        statuses = {}
        more, output = host.fssh_session(binary, work, env, name, [
            (lambda text=f"{kind} {first * BLOCK_SIZE} "
                f"{last * BLOCK_SIZE - 1}\n": faults.write_text(text), None),
            (resize, None), (lambda: faults.unlink(missing_ok=True), None),
            (f"{resize} ", None), ("quit", False)], statuses=statuses)
        faults.unlink(missing_ok=True)
        problems += [f"{name}: {p}" for p in more] + after(name, [])
        if "could not write back" not in output:
            break
        if "Failed to move the log area" in output \
                and "read-only from now on" not in output:
            stopped.add("MoveLog: Could not allocate" in output)
            if statuses.get(f"{resize} ") != 0:
                problems.append(f"{name}: the next try failed")
    if len(stopped) != 2:
        problems.append(f"blocks: {number} errors, and not both in the log")

    # A log that cannot be replayed: the volume is read-only, and the log has
    # to be there for the next try.
    shutil.copy2(before, image)
    with open(image, "r+b") as file:
        file.seek(512 + 96)
        start = struct.unpack("<q", file.read(8))[0]
        file.write(struct.pack("<q", start + 8))
        log = struct.unpack_from("<iHH", before.read_bytes()[:1024], 512 + 88)
        file.seek((log[1] + start) * BLOCK_SIZE)
        file.write(b"\x55" * BLOCK_SIZE)
    contents = image.read_bytes()
    more, output = host.fssh_session(binary, work, env, "read-only", [
        (resize, True), (f"resizefs {20 * mebibyte}", True), ("quit", False)])
    problems += more
    if "Replaying log failed" not in output:
        problems.append("read-only: the log was replayed")
    if image.read_bytes() != contents:
        problems.append("read-only: the volume was changed")
    return problems


def large_groups(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """An allocation group has several bitmap blocks: what moves stays before
    the new end of a smaller volume, also when the only large room is behind."""
    work = work / "groups"
    work.mkdir()
    mebibyte = 1024 * 1024
    image = work / "volume.img"
    with open(image, "wb") as file:
        file.truncate(4096 * mebibyte)
    subprocess.run([str(binary), "--initialize", image.name, "R5 test",
        "block_size 1024"], cwd=work, env=env, check=True,
        capture_output=True, timeout=host.BFS_TIMEOUT)
    with open(image, "rb") as file:
        per_group = struct.unpack_from("<i", file.read(1024), 512 + 72)[0]
    problems = []
    if per_group < 2:
        problems.append("the groups have one bitmap block")
    # Holes of 200 KB, and then a file up to behind the new end
    new = 3000
    commands = [write(f"/myfs/f{i}", "f", 0, 200000) for i in range(40)]
    commands += [write("/myfs/large", "l", 0, 10),
        (f"r5size /myfs/large {(new - 120) * mebibyte} all 0", False),
        write("/myfs/tail", "t", 0, 3000000),
        *((f"rm /myfs/f{i}", False) for i in range(0, 40, 2))]
    more, _ = host.fssh_session(binary, work, env, "files", [*commands,
        ("quit", False)])
    problems += more
    more, output = host.fssh_session(binary, work, env, "smaller", [
        (f"resizefs {new * mebibyte}", False), ("quit", False)])
    problems += more
    if "Need to move data stream" not in output:
        problems.append("nothing had to move")
    more, output = host.fssh_session(binary, work, env, "after", [
        ("r5read /myfs/tail - tail.bin", False), ("checkfs", False),
        ("quit", False)])
    problems += more + host.checkfs_damage(output, 1)
    problems += only("tail", (work / "tail.bin").read_bytes(), b"t" * 3000000)
    return problems


def full_of_holes(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """A file has to move to holes of five blocks. After 524 runs it goes on in
    the double indirect range, where a run is a multiple of four blocks."""
    work = work / "holes"
    work.mkdir()
    mebibyte = 1024 * 1024
    new = 12
    image = work / "volume.img"
    with open(image, "wb") as file:
        file.truncate(24 * mebibyte)
    subprocess.run([str(binary), "--initialize", image.name, "R5 test",
        "block_size 1024"], cwd=work, env=env, check=True,
        capture_output=True, timeout=host.BFS_TIMEOUT)
    problems = []
    before = image.read_bytes()
    # The bitmap starts in the second block. This part of it is for the blocks
    # before the new end.
    bitmap = slice(1024, 1024 + new * 1024 // 8)
    for blocks in (524 * 5 + 1, 524 * 5 + 3, 524 * 5 + 4, 524 * 5 + 1003):
        name = f"{blocks} blocks"
        # The file goes behind the new end: there is no room before it.
        disk = bytearray(before)
        disk[bitmap] = b"\xff" * (new * 1024 // 8)
        image.write_bytes(disk)
        more, _ = host.fssh_session(binary, work, env, f"file of {name}", [
            write("/myfs/file", "f", 0, blocks * 1024 - 10), ("quit", False)])
        disk = bytearray(image.read_bytes())
        disk[bitmap] = before[bitmap]
        free = 0
        for block in range(new * 1024):
            byte, bit = 1024 + block // 8, 1 << block % 8
            if disk[byte] & bit:
                free = 0
            elif free == 5:
                disk[byte] |= bit
                free = 0
            else:
                free += 1
        image.write_bytes(disk)
        grown, output = host.fssh_session(binary, work, env, name, [
            (f"resizefs {new * mebibyte}", False), ("quit", False)])
        more += grown
        if "Need to move data stream" not in output:
            more.append("nothing had to move")
        after, output = host.fssh_session(binary, work, env, f"after {name}", [
            ("r5read /myfs/file - file.bin", False), ("checkfs", False),
            ("quit", False)])
        more += after + [p for p in host.checkfs_damage(output, 1)
            if "could be freed" not in p]
        if re.search(r"\sdouble indirect block runs\s+0 ", output):
            more.append("the file does not have enough runs")
        more += only("file", (work / "file.bin").read_bytes(),
            b"f" * (blocks * 1024 - 10))
        problems += [f"{name}: {p}" for p in more]
    return problems


def many_indices(host, binary: pathlib.Path, work: pathlib.Path, env: dict) \
        -> list[str]:
    """New indices, after something looked at their folder: its tree gets more
    nodes."""
    work = work / "indices"
    work.mkdir()
    mebibyte = 1024 * 1024
    image = work / "volume.img"
    with open(image, "wb") as file:
        file.truncate(24 * mebibyte)
    subprocess.run([str(binary), "--initialize", image.name, "R5 test",
        "block_size 1024"], cwd=work, env=env, check=True,
        capture_output=True, timeout=host.BFS_TIMEOUT)
    new = image.read_bytes()

    def make(first: int, last: int, there: bool = False) -> list:
        # (the names are long, so that there are few in one node)
        return [(f"mkindex R5:{number:03}:{'long' * 8}", there)
            for number in range(first, last)]

    problems = []
    for look in ("checkfs", f"resizefs -n {20 * mebibyte}"):
        for resize in (20, 64):
            name = f"{look}, then {resize} MB"
            for indices in range(10, 34, 4):
                image.write_bytes(new)
                with open(image, "r+b") as file:
                    file.truncate(max(resize, 24) * mebibyte)
                more, output = host.fssh_session(binary, work, env,
                    f"{name} {indices}", [*make(0, indices), (look, False),
                    *make(indices, indices + 12),
                    *([("checkfs", False)] if resize == 64 else []),
                    (f"resizefs {resize * mebibyte}", False),
                    *make(0, indices + 12, True), ("quit", False)])
                more += host.checkfs_damage(output, output.count("checked"))
                after, output = host.fssh_session(binary, work, env,
                    f"after {name} {indices}", [*make(0, indices + 12, True),
                    ("checkfs", False), ("quit", False)])
                more += after + host.checkfs_damage(output, 1)
                more += re.findall(r".*could not be.*|.*invalid b\+tree.*",
                    output)
                problems += [f"{name}, {indices}: {p}" for p in more]
    return problems


def run(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        result) -> None:
    work = work / "log"
    host.clean(work)
    work.mkdir()
    with open(work / "small.img", "wb") as image:
        image.truncate(VOLUME_SIZE)
    process = subprocess.run([str(binary), "--initialize", "small.img",
        "R5 test", f"block_size {BLOCK_SIZE}"], cwd=work, env=env,
        capture_output=True, text=True, timeout=host.BFS_TIMEOUT)
    if process.returncode != 0:
        print(process.stdout + process.stderr)
        result.fail("bfs, log: initialize", "see the output above")
        return

    # fs_shell has a block cache of its own, so the one of the kernel gets the
    # same tests.
    for (name, test, hint), cache in itertools.product(TESTS,
            ("fs_shell", "kernel")):
        label = f"bfs, power cut: {name}, block cache of {cache}"
        print(f"== {label}")
        shell = host.kernel_cache_shell(binary) if cache == "kernel" else binary
        problems = test(Crash(host, shell, work, env, f"{name} {cache}"))
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"{label}: " + "; ".join(problems),
                hint + "; the logs are in generated/quality/bfs/run/log")
        else:
            result.passed.append(label)

    for cache, shell in (("fs_shell", binary),
            ("kernel", host.kernel_cache_shell(binary))):
        label = f"block cache of {cache}: a block given back in a split"
        print(f"== {label}")
        problems = cache_split(host, shell, work, env)
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"{label}: " + "; ".join(problems[:4]),
                "look at write_discarded_blocks_of_parent()")
        else:
            result.passed.append(label)

    print("== bfs: a smaller volume")
    problems = shrink(host, binary, work, env)
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail("bfs, shrink: " + "; ".join(problems[:4]),
            "look at BlockAllocator::Reinitialize()")
    else:
        result.passed.append("bfs: a smaller volume")

    print("== bfs: a smaller volume with inodes behind the new end")
    problems = moving(host, binary, work, env)
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail("bfs, moving: " + "; ".join(problems[:4]),
            "look at ResizeVisitor.cpp; the logs are in "
            "generated/quality/bfs/run/log/moving")
    else:
        result.passed.append("bfs: a smaller volume with inodes to move")

    print("== bfs: a larger volume")
    problems = larger(host, binary, work, env)
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail("bfs, larger: " + "; ".join(problems[:8]),
            "look at ResizeVisitor.cpp and Journal::MoveLog(); the logs are in "
            "generated/quality/bfs/run/log/larger")
    else:
        result.passed.append("bfs: a larger volume")

    for test, name in ((larger_stopped, "a volume that does not get larger"),
            (large_groups, "a smaller volume with large groups"),
            (full_of_holes, "a smaller volume with small holes"),
            (many_indices, "a folder of indices with more nodes")):
        print(f"== bfs: {name}")
        problems = test(host, binary, work, env)
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs, {name}: " + "; ".join(problems[:8]),
                "look at ResizeVisitor.cpp and Journal::MoveLog(); the logs "
                "are in generated/quality/bfs/run/log")
        else:
            result.passed.append(f"bfs: {name}")
