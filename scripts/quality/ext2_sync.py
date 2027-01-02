# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""What sync(), fsync() and the unmount of ext2 leave on the disk (part of the
bfs group of host-tests.py, #5943).

The other cases are about the blocks of a file: a full volume, sizes that end
with an indirect block, and files with holes that Linux tools made.

Each case changes a new volume in ext2_shell with the commands of ext2-sync.cpp.
Then e2fsck has to find nothing, and a new mount has to find every change. The
cases with r5stop end without an unmount: what was synced has to be there.
"""
from __future__ import annotations

import pathlib
import subprocess

EXT3 = "ext3, no extents"
VOLUMES = {
    "ext4": ["-O", "^metadata_csum"],
    EXT3: ["-O", "^metadata_csum,^extents,^64bit"],
    "ext4, no journal": ["-O", "^metadata_csum,^has_journal"],
}
# Without extents and with blocks of 1 KB, a file of 64 MB needs a triple
# indirect block. A block has the numbers of 256 others.
# The log is small, so that a large change has to be written at once.
SMALL_BLOCKS = [*VOLUMES[EXT3], "-b", "1024", "-J", "size=1"]
ALL = 12 + 256 + 256 * 256

# These go through ext2-sync.cpp.
WRAPPED_CALLS = ["fssh_publish_vnode", "fssh_get_vnode", "fssh_file_cache_create",
    "fssh_entry_cache_add", "fssh_entry_cache_add_missing",
    "fssh_entry_cache_remove", "_ZN11Transaction4DoneEb"]

BLOCK = 4096
# The files of r5holes: their size and where they have data, in blocks.
TAIL = (300, range(10))
PIECES = (799, range(0, 800, 2))
INDIRECT = (1102, (0, 1100, 1101))
HOLES = {
    "tail": TAIL, "remove-tail": TAIL, "pieces": PIECES,
    "remove-pieces": PIECES, "indirect": INDIRECT, "remove-indirect": INDIRECT,
    "remove-empty": (300, ()), "middle": (60, (*range(10), *range(50, 60))),
    "reserved": (2, range(2)),
}
# Reserved blocks in so many pieces that their extents need a block.
SCATTERED = {"scattered": (0, range(0))}
SCATTER = [f"fallocate /scattered {block} {block}" for block in range(4, 40, 2)]
FAR = {"far": (2**20 + 1, (2**20,))}

MIX, LEAF = ["r5mix /myfs"], ["r5leaf /myfs"]
CHECK = ["r5check /myfs 9"]
A, B = "r5write /myfs/a", "r5write /myfs/b"
BOTH = ["r5read /myfs/a", "r5read /myfs/b"]

# name, commands, how it ends, commands after a new mount
CASES = [
    ("a change after sync(), then unmount", [A, "sync", B], "quit", BOTH),
    ("a second sync(), then no unmount", [A, "sync", B, "sync"], "r5stop",
        BOTH),
    ("fsync(), then no unmount", [A, "sync", B, "r5fsync /myfs/b"], "r5stop",
        BOTH),
    ("freed extent blocks used for data", LEAF, "quit", CHECK),
    ("freed extent blocks, sync(), no unmount", [*LEAF, "sync"], "r5stop",
        CHECK),
    ("files cut during sync()", MIX, "quit", CHECK),
    ("files cut during sync(), no unmount", [*MIX, "sync"], "r5stop",
        CHECK),
    ("change time", ["r5times /myfs/times"], "quit", ["ls /myfs/times"]),
    ("fdatasync(), then no unmount", [A, "sync", "r5fdatasync /myfs/b"],
        "r5stop", BOTH),
    ("the drive writes its cache", [A, "r5flush /myfs/b {events}"], "quit",
        BOTH),
    ("a full volume", ["r5full /myfs"], "quit", [A, A.replace("write", "read")]),
    ("two threads append", ["r5append /myfs/a"], "quit", []),
    ("a file of 12 blocks", [f"r5edge /myfs/a {BLOCK} 12 1036"], "quit", []),
    ("files with holes", ["r5holes /myfs {reserved}"], "quit", []),
    ("reserved blocks in pieces", ["r5extend /myfs/scattered 0 {fill}"], "quit",
        []),
    ("a hole of 4 GB", ["r5far /myfs/far"], "quit", []),
    ("names of unfinished files", ["r5lookup /myfs"], "quit", []),
    ("names that come and go", ["r5names /myfs"], "quit", []),
    ("the number of a removed file", ["r5number /myfs"], "quit", []),
    ("a name for the volume during a write", ["r5label /myfs/a"], "quit", []),
]
# The descriptor of a block group has a checksum, also without metadata_csum.
GROUP_CHECKSUMS = ["-O", "^metadata_csum,uninit_bg"]
GROUP_CASES = [
    ("a node is freed, others are read", ["r5group /myfs make"], "quit",
        ["r5group /myfs"]),
    ("a node that was never used", ["r5never /myfs"], "quit", []),
]
# With metadata_csum, everything has one.
CHECKSUMS = {
    "ext4, all checksums": ["-O", "^orphan_file"],
    "ext4, all checksums, 32 bit": ["-O", "^orphan_file,^64bit"],
}
CHECKSUM_CASES = [*GROUP_CASES, *(case for case in CASES if case[0] in (
    "a change after sync(), then unmount", "fsync(), then no unmount",
    "files cut during sync(), no unmount", "names of unfinished files",
    "the number of a removed file", "a name for the volume during a write"))]
# The descriptors are spread over the volume, as mke2fs does for very large ones.
# With blocks of 1 KB, a volume of 320 MB has 3 blocks of them: in the groups 0, 16
# and 32.
META_GROUPS = ["-b", "1024", "-J", "size=1"]
META_VOLUMES = {
    "ext4, groups of descriptors": ["-O",
        "^metadata_csum,meta_bg,^resize_inode", *META_GROUPS],
    "ext4, groups of descriptors, all checksums": ["-O",
        "meta_bg,^resize_inode,^orphan_file", *META_GROUPS],
}
META_CASES = [case for case in CASES if case[0] in (
    "a change after sync(), then unmount", "fsync(), then no unmount",
    "files cut during sync(), no unmount", "names that come and go")]
# These numbers say where the descriptors and the super block are.
DAMAGED = {
    "the first group of descriptors": "first_meta_bg 4294967295",
    "the first data block": "first_data_block 0",
}
# only for SMALL_BLOCKS
SMALL_CASES = [
    ("an error while the log is written", ["r5logfail /myfs/a /myfs/b"],
        "quit", ["r5read /myfs/a"]),
    ("the drive cannot write its cache", ["r5flushfail /myfs/a /myfs/b"],
        "quit", ["r5read /myfs/a"]),
    ("a full log and a block that cannot be written", ["r5badblock /myfs"],
        "quit", ["ls /myfs/bad0"]),
    ("a stop between two parts of a change", ["sync"],
        "r5split /myfs/a /myfs/b", ["ls /myfs/a", "ls /myfs/b"]),
    ("indirect blocks", ["r5blocks"], "quit", []),
    ("sizes with indirect blocks",
        [f"r5edge /myfs/a 1024 12 268 {ALL} {ALL + 10} {ALL + 1000} 268 5"],
        "quit", []),
]


def make_files(folder: pathlib.Path, files: dict) -> None:
    folder.mkdir(exist_ok=True)
    for file in folder.iterdir():
        file.unlink()
    for name, (size, data) in files.items():
        with open(folder / name, "wb") as file:
            for block in data:
                file.seek(block * BLOCK)
                file.write(b"L" * BLOCK)
            file.truncate(size * BLOCK)


def check_split(image: pathlib.Path) -> list[str]:
    """The first of the two parts is in the log, and nothing is in its place yet.
    The super block in the log has to be the one of that part: only the first
    file has blocks. The log itself is read, as nobody can replay it (#5946)."""
    data = image.read_bytes()
    size = 1024

    def field(block: int, offset: int, length: int) -> bytes:
        return data[block * size + offset:block * size + offset + length]

    def free(block: int) -> int:
        return int.from_bytes(field(block, 12, 4), "little")

    # (the others are the copies at the start of a block group)
    logged = [block for block in range(2, len(data) // size)
        if field(block, 56, 2) == b"\x53\xef"
        and field(block, 104, 16) == field(1, 104, 16)
        and block % 8192 != 1]
    if not logged:
        return ["no super block in the log"]
    file = 135 * 1024
        # blocks of one of the files of r5split, without the indirect ones
    used = free(1) - min(map(free, logged))
    if not file < used < file * 3 // 2:
        return [f"the first part uses {used} blocks, not a bit over {file}"]
    return []


def check(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        tag: str, options: list[str], case: tuple) -> list[str]:
    _, commands, end, after = case
    image = work / "volume.img"
    # (a file of 4 GB needs a triple indirect block, and those tools are slow)
    extents = "^extents" not in options[1]
    commands = [command.format(reserved=int(extents),
        # more than the largest free part, so that the file also needs the
        # block that had its extents
        fill=2760 if extents else 2500,
        # the log, its commit block, the blocks in their place, the start
        # of the log, an empty log
        events="WF" * (1 if "^has_journal" in options[1] else 4))
        for command in commands]
    files = HOLES if commands[0].startswith("r5holes") else \
        FAR if commands[0].startswith("r5far") else \
        SCATTERED if commands[0].startswith("r5extend") else {}
    if files:
        make_files(work / "files", files)
        options = [*options, "-d", "files"]
    # The files of r5leaf have to need the blocks that were freed.
    megabytes = 16 if commands[0] in (LEAF[0], "r5full /myfs") \
        or files is SCATTERED else \
        320 if "meta_bg" in options[1] \
        or commands[0].startswith("r5logfail") \
        or end.startswith("r5split") else \
        128 if "1024" in options else 64
    with open(image, "wb") as file:
        # not zeros, to see when a file shows what the disk held
        file.write(b"Z" * (megabytes * 1024 * 1024))
    subprocess.run(["mkfs.ext4", "-q", "-F", "-E",
        "nodiscard,lazy_itable_init=0", *options, image.name], cwd=work,
        env=env, check=True, capture_output=True)
    if commands[0].startswith("r5never"):
        host.ext2_volume.fill_never_used(image)
    if extents and ("reserved" in files or "scattered" in files):
        (work / "reserve").write_text("\n".join(SCATTER
            if "scattered" in files else ["fallocate /reserved 2 60"]) + "\n")
        subprocess.run(["debugfs", "-w", "-f", "reserve", image.name],
            cwd=work, env=env, check=True, capture_output=True)

    problems, output = host.fssh_session(binary, work, env, f"{tag}-1",
        [(command, False) for command in [*commands, end]])
    # r5stop and r5split have no answer.
    if end != "quit":
        problems = [p for p in problems if f"'{end}'" not in p]
    if commands[0].startswith(("r5flushfail", "r5badblock")):
        if "Unmounting FS failed" not in output:
            problems.append("the unmount gave no error")
        else:
            problems = [p for p in problems if "exit status 1" not in p]
    said = [line for line in output.splitlines()
        if line.startswith("r5ext2: ")]
    if problems or said:
        return said or problems[:4]

    fsck = subprocess.run(["e2fsck", "-f", "-n", image.name], cwd=work,
        env=env, capture_output=True, text=True)
    (work / f"{tag}-e2fsck.log").write_text(fsck.stdout + fsck.stderr)
    said = [] if fsck.returncode == 0 else ["e2fsck: " + line
        for line in fsck.stdout.splitlines()[1:]
        if line and not line.startswith("Pass ")][:4]

    problems, output = host.fssh_session(binary, work, env, f"{tag}-2",
        [(command, False) for command in [*after, "quit"]])
    said += [line for line in output.splitlines()
        if line.startswith("r5ext2: ")] or problems[:4]
    if end.startswith("r5split"):
        said += check_split(image)
    return said


def check_damaged(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        tag: str, change: str) -> list[str]:
    image = work / "volume.img"
    with open(image, "wb") as file:
        file.truncate(320 * 1024 * 1024)
    subprocess.run(["mkfs.ext4", "-q", "-F",
        *META_VOLUMES["ext4, groups of descriptors"], image.name], cwd=work,
        env=env, check=True, capture_output=True)
    subprocess.run(["debugfs", "-w", "-R", f"set_super_value {change}",
        image.name], cwd=work, env=env, check=True, capture_output=True)
    _, output = host.fssh_session(binary, work, env, tag,
        [("ls /myfs", False), ("quit", False)])
    return [] if "Mounting FS failed" in output \
        else ["the volume was mounted"]


def run(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        result) -> None:
    for number, (name, change) in enumerate(DAMAGED.items()):
        label = f"ext2, damaged: {name}"
        print(f"== {label}")
        said = check_damaged(host, binary, work, env, f"damaged-{number}",
            change)
        if said:
            result.fail(f"{label}: " + "; ".join(said),
                "such a volume is refused")
        else:
            result.passed.append(label)
    volumes = [(kind, options, CASES) for kind, options in VOLUMES.items()]
    volumes.append(("ext3, blocks of 1 KB", SMALL_BLOCKS, SMALL_CASES))
    volumes.append(("ext4, checksums of groups", GROUP_CHECKSUMS, GROUP_CASES))
    volumes += [(kind, options, CHECKSUM_CASES)
        for kind, options in CHECKSUMS.items()]
    volumes += [(kind, options, META_CASES)
        for kind, options in META_VOLUMES.items()]
    for volume, (kind, options, cases) in enumerate(volumes):
        for number, case in enumerate(cases):
            label = f"ext2, sync: {kind}: {case[0]}"
            print(f"== {label}")
            said = check(host, binary, work, env, f"sync-{volume}-{number}",
                options, case)
            if said:
                result.fail(f"{label}: " + "; ".join(said),
                    "sync(), fsync() and the unmount write every transaction, "
                    "and a new block has no old contents in the block cache "
                    "(docs/KERNEL.md, \"The log of ext2\")")
            else:
                result.passed.append(label)
