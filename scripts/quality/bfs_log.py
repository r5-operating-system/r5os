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
            commands.append((f"ls {path}" if path.endswith("/")
                else f"r5read {path} - {number}.bin", None))
        statuses: dict = {}
        problems, output = self.host.fssh_session(self.binary, work, env,
            "check", [*commands, ("checkfs", False), ("quit", False)],
            statuses=statuses)
        problems += self.host.checkfs_damage(output, 1)
        seen: dict = {}
        for number, path in enumerate(files):
            if statuses.get(commands[number][0]) != 0:
                seen[path] = None
            elif path.endswith("/"):
                seen[path] = {name: mode for mode, name in re.findall(
                    r"^[-d](\S{9}).* (\S+)$", output, re.MULTILINE)}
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
        changes = [write("/myfs/d/large", "x", 0, len(large)), ("r5chmods /myfs/d b 400", False)]
    return crash.run([
            ("mkdir /myfs/d", False), ("touch /myfs/d/large", False),
            ("r5batch /myfs/d b 200", False), ("sync", False),
            ("r5batch /myfs/d b 400 200", False), ("sync", False),
            ("mkdir /myfs/old", False), ("r5batch /myfs/old o 100", False),
            ("sync", False), ("r5fill /myfs/fill", False)],
        [(f"rm /myfs/old/o{i}", False) for i in range(100)] + changes + [
            ("r5fsync /myfs/d/large", False), crash.mark("fsync"),
            ("sync", False), crash.mark("all")],
        # Earlier the removed files can be damaged, and with grows_in_split the
        # entry before the split has them as well, so that a replay puts them
        # back. That is #5863, not this.
        ["/myfs/d/large"], judge, "all" if grows_in_split else "fsync")


def reused_in_split(crash: Crash) -> list[str]:
    return reused(crash, True)


def reused_before_split(crash: Crash) -> list[str]:
    return reused(crash, False)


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
)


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
