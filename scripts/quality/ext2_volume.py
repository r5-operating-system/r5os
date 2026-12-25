# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The ext2 group of host-tests.py: every way a rename, rmdir or unlink can go.

It builds the ext2 file system with R5's copies laid over the Haiku files, and
fs_shell around it, as bfs_shell is built. Each case starts from a fresh volume
that mke2fs made, runs a few system calls and checks their status, and then
Linux's own tools judge the volume: e2fsck may not find anything wrong, and
debugfs reads the files back. Some cases first change the volume the way another
kernel or a fault would leave it.
"""
from __future__ import annotations

import concurrent.futures
import errno
import functools
import os
import pathlib
import re
import select
import shutil
import struct
import subprocess

TIMEOUT = 30
TOOLS = ["mke2fs", "e2fsck", "debugfs"]
SHELL = pathlib.Path(__file__).resolve().parent / "ext2_shell"

VOLUMES = {
    "ext2": ["-t", "ext2", "-b", "1024"],
    "ext3": ["-t", "ext3", "-b", "1024"],
    "ext4-no-checksums": ["-t", "ext4", "-b", "1024",
        "-O", "^metadata_csum,^orphan_file"],
    "ext4": ["-t", "ext4", "-b", "4096", "-O", "^orphan_file"],
    "ext4-small-blocks": ["-t", "ext4", "-b", "1024", "-O", "^orphan_file"],
    "ext4-no-index": ["-t", "ext4", "-b", "1024",
        "-O", "^dir_index,^orphan_file"],
}
# Only the cases for them run on these.
LARGE_VOLUMES = {
    # Room for an extent of 32768 blocks, the most there can be: no copies of
    # the super block in between.
    "ext4-long": ["-t", "ext4", "-b", "4096", "-O",
        "^orphan_file,^resize_inode,sparse_super2"],
    # Several block groups with such a copy.
    "ext4-backups": ["-t", "ext4", "-b", "1024", "-O", "^orphan_file"],
    # None of them, so an extent can take up several groups.
    "ext4-groups": ["-t", "ext4", "-b", "1024", "-O",
        "^orphan_file,^resize_inode,sparse_super2"],
}
SIZES = {"ext4-long": "512M", "ext4-backups": "80M", "ext4-groups": "128M"}
INDEXED_SMALL_BLOCKS = ["ext2", "ext3", "ext4-no-checksums",
    "ext4-small-blocks"]
# The hash of a name depends on this. With it, the names in SAME_HASH all have
# the hash 0x5484f44e (debugfs: dx_hash -h half_md4 -s <seed> <name>), and only
# three of them fit into a block of 1 KB. Those in TINY have a higher one.
HASH_SEED = "01000000-0200-0000-0300-000004000000"
SAME_HASH = ["c" * 242 + end for end in ("013d088c", "01d78a10", "03336001",
    "040e3ff0", "049388d2")]
TINY = [f"t{i:02d}" for i in (0, 1, 3, 4, 6, 7, 8, 9, 10, 11, 12, 16, 17, 18,
    20, 21, 22)]

# Kernel headers fs_shell stands in for: ext2_host.h has what they declare.
WRAPPED_HEADERS = """ByteOrder.h Drivers.h KernelExport.h NodeMonitor.h OS.h
    SupportDefs.h debug.h file_cache.h fs_cache.h fs_info.h fs_interface.h fs_volume.h io_requests.h
    kernel.h lock.h util/AutoLock.h util/DoublyLinkedList.h
    util/kernel_cpp.h""".split()

BIG = [f"a_rather_long_file_name_{i:04d}" for i in range(400)]
# Three of these fill a block of 1 KB.
WIDE = [f"{i:04d}" + "w" * 246 for i in range(366)]
MOVED = [letter * length for letter in "ABC"
    for length in (1, 2, 3, 4, 5, 8, 11, 12, 13, 20, 28, 29, 36, 60, 100, 200,
        255)]
# Needs double indirect blocks, and shell commands that write it in parts.
LARGE = "0123456789abcde\n" * (3 * 65536)
# More than one extent of 32768 blocks of 4 KB. Every line is another one.
LONG = "".join(f"{i:0255d}\n" for i in range(600000))
# Files with holes: where they have data, and their size. The blocks of the last
# one take three levels to find.
SPARSE = {
    "hole": ([], 1 << 20),
    "hole-start": ([700000], 1 << 20),
    "hole-end": ([0], 1 << 20),
    "hole-mid": ([0, 30000, 700000], 1 << 20),
    "hole-far": ([0, 80 << 20], 90 << 20),
    "hole-far-end": ([0], 90 << 20),
    # Too many extents for one block, and a hole after each of them.
    "hole-comb": (list(range(0, 400 * 8192, 8192)), 400 * 8192),
}
PART = LARGE[:1024] + "\0" * 1024 + LARGE[2048:8192]
# The same number of blocks as append_in_turn writes. 336 extents are the most
# with one level of blocks that list them, 7056 with two (blocks of 1 KB).
def numbered(count: int) -> str:
    return "".join(f"{i:01023d}\n" for i in range(count))


ANY_ERROR = -1
# Not a command: the volume is mounted again.
REMOUNT = ("remount", 0)

# Name: (system calls and the errno they must give, files that must be there
# with their content (None: any), names that must be gone). With several errno
# values, a call may give any of them, but each has to come up once.
CASES = {
    "nothing": ([], {}, []),
    "file-new": ([("rename f n", 0)],
        {"n": "f"},
        ["f"]),
    "file-over-file": ([("rename f g", 0)],
        {"g": "f"},
        ["f"]),
    "file-over-file-otherdir": ([("rename f full/x", 0)],
        {"full/x": "f"},
        ["f"]),
    "file-over-folder": ([("rename f empty", errno.EISDIR)],
        {"f": "f", "empty": None},
        []),
    "folder-over-file": ([("rename src f", errno.ENOTDIR)],
        {"f": "f", "src/f1": "f1"},
        []),
    "folder-new-same-parent": ([("rename src n", 0)],
        {"n/f1": "f1"},
        ["src"]),
    "folder-new-other-parent": ([("rename src p2/n", 0)],
        {"p2/n/sub/inner": "inner"},
        ["src"]),
    "folder-over-empty-same-parent": ([("rename p1/d1 p1/d2", 0)],
        {"p1/d2": None},
        ["p1/d1"]),
    "folder-over-empty-other-parent": ([("rename src p2/empty", 0)],
        {"p2/empty/f1": "f1"},
        ["src"]),
    "folder-over-full": ([("rename src full", errno.ENOTEMPTY)],
        {"full/x": "x", "full/y/z": "z", "src/f1": "f1"},
        []),
    "folder-over-full-otherdir": ([("rename a/b full", errno.ENOTEMPTY)],
        {"full/x": "x", "a/b/c/deep": "deep"},
        []),
    "folder-over-emptysub": ([("rename src emptysub", errno.ENOTEMPTY)],
        {"emptysub/only": None, "src/f1": "f1"},
        []),
    "folder-over-own-parent": ([("rename a/b a", errno.ENOTEMPTY)],
        {"a/b/c/deep": "deep", "a/f": "af"},
        []),
    "into-itself": ([("rename a a/n", errno.EINVAL)],
        {"a/b/c/deep": "deep"},
        []),
    "into-itself-nested": ([("rename a/b a/b/n", errno.EINVAL)],
        {"a/b/c/deep": "deep"},
        []),
    "into-child": ([("rename a a/b/n", errno.EINVAL)],
        {"a/b/c/deep": "deep"},
        []),
    "into-grandchild": ([("rename a a/b/c/n", errno.EINVAL)],
        {"a/b/c/deep": "deep"},
        []),
    "up": ([("rename a/b/c c", 0)],
        {"c/deep": "deep"},
        ["a/b/c"]),
    "same-hardlink": ([("rename h1 h2", 0)],
        {"h1": "h", "h2": "h"},
        []),
    "over-hardlink": ([("rename f h2", 0)],
        {"h1": "h", "h2": "f"},
        ["f"]),
    "fifo": ([("rename fifo p2/fifo", 0)],
        {},
        ["fifo"]),
    "symlink": ([("rename link p2/link", 0)],
        {},
        ["link"]),
    # Linux allows a target of 4095 characters, R5 a path of 1023. One that is
    # longer may not lead to the file that its first part names.
    "link-long": ([("write /myfs/fits 0 1", 0),
        ("write /myfs/one-more 0 1", errno.ENAMETOOLONG),
        ("write /myfs/cut 0 1", errno.ENAMETOOLONG)],
        {"f": "W", "g": "g"},
        []),
    "big-move": ([("rename big p2/big", 0)],
        {"p2/big/a_rather_long_file_name_0399": ""},
        ["big"]),
    "into-big": ([("rename f big/zz", 0),
        ("rename src big/dd", 0)],
        {"big/zz": "f", "big/dd/f1": "f1"},
        ["f", "src"]),
    "in-big": ([(f"rename big/{BIG[i]} big/b_{i}", 0) for i in range(60)],
        {"big/b_59": ""},
        ["big/a_rather_long_file_name_0000"]),
    "big-full-target": ([("rename src big", errno.ENOTEMPTY)],
        {"big/a_rather_long_file_name_0007": "", "src/f1": "f1"},
        []),
    "big-empty-target": ([(f"unlink bigempty/{name}", 0) for name in BIG]
        + [("rename src bigempty", 0)],
        {"bigempty/f1": "f1"},
        ["src"]),
    "rmdir-full": ([("rmdir full", errno.ENOTEMPTY)],
        {"full/x": "x", "full/y/z": "z"},
        []),
    "rmdir-emptysub": ([("rmdir emptysub", errno.ENOTEMPTY)],
        {"emptysub/only": None},
        []),
    "rmdir-empty": ([("rmdir p2/empty", 0),
        ("rmdir empty", 0)],
        {},
        ["empty", "p2/empty"]),
    "there-and-back": ([("rename src p2/n", 0),
        ("rename p2/n src", 0),
        ("rename src p2/n", 0),
        ("rename p2/n p2/empty", 0),
        ("rename p2/empty empty", 0),
        ("rmdir empty", errno.ENOTEMPTY)],
        {"empty/sub/inner": "inner"},
        ["src"]),
    "reuse": ([("rename src p2/empty", 0),
        ("mkdir /myfs/new1", 0),
        ("mkdir /myfs/new2", 0),
        ("rename new1 new2", 0),
        ("rmdir new2", 0)],
        {"p2/empty/f1": "f1"},
        ["new1", "new2"]),
    "unlink-folder": ([("unlink empty", errno.EISDIR),
        ("unlink full", errno.EISDIR)],
        {"empty": None, "full/x": "x"},
        []),
    "rmdir-file": ([("rmdir f", errno.ENOTDIR)],
        {"f": "f"},
        []),
    "big-rm-all": ([(f"unlink big/{name}", 0) for name in BIG],
        {},
        [f"big/{name}" for name in BIG]),
    "big-rm-all-back": ([(f"unlink big/{name}", 0) for name in reversed(BIG)]
        + [("rmdir big", 0)],
        {},
        ["big"]),
    "big-there-and-back": ([("rename big p2/big", 0),
        ("rename p2/big big", 0),
        ("rename big a/b/big", 0),
        ("rename a/b/big/a_rather_long_file_name_0003 three", 0)],
        {"three": "", "a/b/big/a_rather_long_file_name_0005": ""},
        ["big"]),
    "abort": ([("cd /myfs/p2/empty", 0),
        ("rename src p2/empty", ANY_ERROR),
        ("mkdir /myfs/p2/empty/n", 0)],
        {"p2/empty/n": None},
        []),
    "parent-loop": ([("rename src a/b/c/n", ANY_ERROR)],
        {"src": None},
        []),
    "link-limit": ([("rename src p2/n", errno.EMLINK),
        ("mkdir /myfs/p2/m", errno.EMLINK),
        ("rename f p2/f", 0),
        ("mkdir /myfs/n", 0)],
        {"src/f1": "f1", "p2/f": "f", "n": None},
        ["p2/n", "p2/m"]),
    "link-many": ([("rmdir p1/d1", 0),
        ("rename p1/d2 d2", 0),
        ("rename f p1/f", 0)],
        {"d2": None, "p1/f": "f"},
        ["p1/d1"]),
    "link-too-high": ([("rmdir empty", 0)],
        {},
        ["empty"]),
    # fails when the target folder has already grown by a block
    "abort-grown": ([(f"rename src wide/{'n' * 250}", ANY_ERROR),
        (f"unlink big/{BIG[0]}", 0)],
        {},
        [f"wide/{'n' * 250}", f"big/{BIG[0]}"]),
    "times": ([("rename f p2/f", 0),
        ("unlink full/x", 0),
        ("rmdir p1/d1", 0),
        ("mkdir /myfs/a/n", 0)],
        {"p2/f": "f"},
        ["f"]),
    # Linux leaves the first entry of a block in place, without an inode.
    "dead-first": ([(f"rename bigempty/{old} big/{new}", 0)
            for old, new in zip(BIG, MOVED)],
        {f"big/{name}": "" for name in MOVED},
        []),
    "dead-first-no-name": ([(f"rename bigempty/{old} big/{new}", 0)
            for old, new in zip(BIG, MOVED)],
        {f"big/{name}": "" for name in MOVED},
        []),
    # The first file is gone when the folder gets an index.
    "first-split": ([(f"rename bigempty/{BIG[i]} few/{i:0100d}", 0)
            for i in range(60)],
        {f"few/{i:0100d}": "" for i in range(60)},
        []),
    "first-split-own": ([("unlink few/@first@", 0)]
        + [(f"rename bigempty/{BIG[i]} few/{i:0100d}", 0)
            for i in range(60)],
        {f"few/{i:0100d}": "" for i in range(60)},
        []),
    "same-hash": ([(f"rename h1 same/{SAME_HASH[3]}", 0),
        (f"rename f same/{SAME_HASH[4]}", 0),
        (f"rename g same/{SAME_HASH[0]}", 0),
        (f"rename same/{SAME_HASH[2]} n2", 0),
        (f"rename same/{SAME_HASH[1]} n1", 0),
        (f"unlink same/{SAME_HASH[3]}", 0)],
        {f"same/{SAME_HASH[0]}": "g", f"same/{SAME_HASH[4]}": "f",
            "n1": "1", "n2": "2"},
        [f"same/{SAME_HASH[1]}", f"same/{SAME_HASH[2]}",
            f"same/{SAME_HASH[3]}"]),
    # Half of the names is more than a block here.
    "same-hash-split": ([(f"rename f tight/{SAME_HASH[3]}", 0),
        (f"rename g tight/{SAME_HASH[4]}", 0)]
        + [(f"rename tight/{SAME_HASH[i]} n{i}", 0) for i in range(5)]
        + [(f"rename n{i} tight/{SAME_HASH[i]}", 0) for i in range(5)],
        {f"tight/{name}": content
            for name, content in zip(SAME_HASH, "012fg")}
        | {f"tight/{name}": "" for name in TINY},
        ["n0", "n4"]),
    "index-full": ([(f"rename bigempty/{BIG[i]} wide/{i:0250d}",
            (0, errno.ENOSPC)) for i in range(40)]
        + [("mkdir /myfs/n", 0)],
        {f"wide/{name}": "" for name in WIDE},
        []),
    "disk-full": ([(f"rename bigempty/{BIG[i]} few/{i:0250d}",
            (0, errno.ENOSPC)) for i in range(40)]
        + [("rename g p2/g", 0),
            ("unlink f", 0)],
        {f"few/{name}": "" for name in BIG[:10]} | {"p2/g": "g"},
        ["f"]),
    "write": ([("cp :@work@/large /myfs/n", 0),
        ("truncate /myfs/n 1500000", 0),
        ("cp -f :@work@/large /myfs/f", 0),
        ("truncate /myfs/f 5000", 0),
        ("cp -f :@work@/large /myfs/g", 0),
        ("truncate /myfs/g 0", 0),
        ("cp :@work@/large /myfs/m", 0),
        ("unlink m", 0),
        ("cp :@work@/large /myfs/o", 0)],
        {"n": LARGE[:1500000], "f": LARGE[:5000], "g": "", "o": LARGE},
        ["m"]),
    "holes": ([(f"unlink {name}", 0) for name in SPARSE]
        + [("cp :@work@/large /myfs/n", 0)],
        {"n": LARGE},
        list(SPARSE)),
    "holes-truncate": ([(f"truncate /myfs/{name} 40000", 0) for name in SPARSE]
        + [("cp :@work@/large /myfs/n", 0)],
        {"n": LARGE},
        []),
    # From the start of a block: ext2 can't write into a hole. The file cache of
    # the shell can't write zeros, so only e2fsck judges this one.
    "holes-grow": ([(f"truncate /myfs/{name} {size}", 0)
            for size in (40960, 512000) for name in SPARSE]
        + [(f"truncate /myfs/{name} 1228800", 0) for name in SPARSE]
        + [("cp :@work@/large /myfs/n", 0)],
        {"n": LARGE, **dict.fromkeys(SPARSE)},
        []),
    "holes-read": ([(f"cp /myfs/{name} :@case@/{name}", 0) for name in SPARSE],
        dict.fromkeys(SPARSE),
        []),
    # ext2 can't write into a hole. It has to say so.
    "holes-write": ([("write /myfs/hole-mid 40960 4096", errno.EOPNOTSUPP),
        ("write /myfs/hole-start 600000 150000", errno.EOPNOTSUPP),
        ("write /myfs/hole-far-end 47185920 4096", errno.EOPNOTSUPP),
        ("cp :@work@/large /myfs/n", 0),
        ("write /myfs/n 3141632 8192", 0)],
        {"n": LARGE[:3141632] + "W" * 8192, "hole-mid": None},
        []),
    # A page of 4 KB has four blocks of 1 KB. One without a hole can't be written
    # if there is a hole next to it: the file cache writes the whole page.
    "holes-page": ([("write /myfs/part 0 100", errno.EOPNOTSUPP),
        ("write /myfs/part 2048 1024", errno.EOPNOTSUPP),
        ("write /myfs/part 4096 5000", 0),
        ("write /myfs/part-end 3000 5000", errno.EOPNOTSUPP),
        ("truncate /myfs/part-end 10000", errno.EOPNOTSUPP)],
        {"part": PART[:4096] + "W" * 5000,
            "part-end": "\0" * 1024 + LARGE[1024:3000]},
        []),
    # The file map ends in the middle of a block, and goes on from there.
    "cut-append": ([command for cut in (100, 5000, 70001) for command in (
            (f"cp :@work@/large /myfs/n{cut}", 0),
            (f"truncate /myfs/n{cut} {cut}", 0),
            (f"write /myfs/n{cut} {cut} 100000", 0))],
        {f"n{cut}": LARGE[:cut] + "W" * 100000 for cut in (100, 5000, 70001)},
        []),
    # A hole of 4 GB: its length does not fit into 32 bits.
    "hole-huge": ([("zeros /myfs/huge 0 65536", 0),
        (f"zeros /myfs/huge {(4 << 30) - 65536} 65536", 0)],
        {},
        []),
    "long-extent": ([("cp :@work@/long /myfs/n", 0)],
        {"n": LONG},
        []),
    # All blocks at once. As in holes-grow, only e2fsck judges it.
    "long-extent-at-once": ([("truncate /myfs/f 200000000", 0),
        ("truncate /myfs/f 150000000", 0)],
        {},
        []),
    # Block groups that start with a copy of the super block, and have no
    # bitmap yet.
    "uninit": ([(f"cp :@work@/large /myfs/n{i}", 0) for i in range(20)],
        {f"n{i}": LARGE for i in range(20)},
        []),
    "extents-many": ([("append_in_turn /myfs/n /myfs/m 275", 0), REMOUNT] * 8
        + [("append_in_turn /myfs/n /myfs/m 200", 0),
        ("truncate /myfs/n 409600", 0),
        ("unlink f", 0)],
        {"n": numbered(400), "m": numbered(2400)},
        ["f"]),
    "extents-most": ([("append_in_turn /myfs/n /myfs/m 1500", 0), REMOUNT] * 5
        + [("unlink n", 0)],
        {"m": numbered(7500)},
        ["n"]),
    # Its extents end where a block group ends.
    "groups-free": ([("truncate /myfs/f 60000000", 0),
        REMOUNT,
        ("unlink f", 0)],
        {},
        ["f"]),
    # What fallocate leaves on Linux: blocks that belong to the file, with old
    # data of other files in them.
    "unwritten": ([("write /myfs/last 65536 8192", 0),
        ("zeros /myfs/last 8192 57344", 0),
        ("zeros /myfs/inside 8192 57344", 0),
        ("write /myfs/inside 0 8192", 0),
        ("write /myfs/inside 16384 4096", errno.EOPNOTSUPP),
        ("write /myfs/inside 4096 8192", errno.EOPNOTSUPP),
        ("write /myfs/inside 65536 8192", 0),
        ("truncate /myfs/shorter 32768", 0),
        ("write /myfs/behind 6000 100000", 0),
        ("unlink behind2", 0),
        ("unlink nothing", 0),
        REMOUNT,
        ("zeros /myfs/inside 8192 57344", 0),
        ("zeros /myfs/shorter 8192 24576", 0)],
        {"inside": "W" * 8192 + "\0" * 57344 + "W" * 8192,
            "last": "D" * 8192 + "\0" * 57344 + "W" * 8192,
            "shorter": "D" * 8192 + "\0" * 24576,
            "behind": "D" * 6000 + "W" * 100000},
        ["behind2", "nothing"]),
    "hollow": ([("rmdir bigempty", 0)],
        {},
        ["bigempty"]),
    **{f"hollow-{fault}": ([("rmdir bigempty", ANY_ERROR),
            ("rename src bigempty", ANY_ERROR)],
        {"bigempty": None, "src/f1": "f1"},
        []) for fault in ("zero-length", "too-long", "no-name", "hole")},
}
ONLY_ON = {"index-full": INDEXED_SMALL_BLOCKS,
    "link-long": ["ext4"],
    "holes-page": [*INDEXED_SMALL_BLOCKS, "ext4-no-index"],
    "long-extent": ["ext4-long"],
    "long-extent-at-once": ["ext4-long"], "uninit": ["ext4-backups"],
    "extents-many": ["ext4-no-checksums", "ext4-small-blocks"],
    "extents-most": ["ext4-backups"], "groups-free": ["ext4-groups"],
    "unwritten": ["ext4-no-checksums", "ext4", "ext4-small-blocks"]}

# What debugfs does to the volume first, and what it does afterwards, before
# e2fsck looks: that repairs the damage, and nothing else.
DAMAGE = {
    # the move fails halfway: the empty directory it replaced has to stay
    "abort": ["unlink src/.."],
    "abort-grown": ["unlink src/.."],
    "parent-loop": ["unlink a/b/c/..", "link a/b/c a/b/c/.."],
    "link-limit": ["set_inode_field p2 links_count 65000"],
    "link-many": ["set_inode_field p1 links_count 1"],
    "link-too-high": ["set_inode_field empty links_count 5"],
    "times": [f"set_inode_field {folder} {field} 20200101"
        for folder in ("/", "p1", "p2", "full", "a")
        for field in ("mtime", "ctime")],
}
REPAIR = {
    "abort": ["link / src/.."],
    "abort-grown": ["link / src/.."],
    "parent-loop": ["unlink a/b/c/..", "link a/b a/b/c/.."],
    "link-limit": ["set_inode_field p2 links_count 3"],
    "link-many": ["set_inode_field p1 links_count 2"],
}


# #pragma mark - changes debugfs cannot make


def debugfs(image: pathlib.Path, requests: list[str], write: bool = False,
        may_fail: bool = False) -> str:
    process = subprocess.run(["debugfs", *(["-w"] if write else []), "-f", "-",
        str(image)], input="\n".join(requests) + "\n", check=True,
        capture_output=True, text=True, timeout=TIMEOUT)
    # The only thing on stderr should be its version.
    errors = process.stderr.splitlines()[1:]
    if errors and not may_fail:
        raise RuntimeError(f"debugfs {requests[0]}: {errors[0]}")
    return process.stdout


@functools.cache
def crc32c_table() -> list[int]:
    table = []
    for value in range(256):
        for _ in range(8):
            value = value >> 1 ^ (0x82f63b78 if value & 1 else 0)
        table.append(value)
    return table


def crc32c(checksum: int, data: bytes) -> int:
    table = crc32c_table()
    for byte in data:
        checksum = checksum >> 8 ^ table[(checksum ^ byte) & 0xff]
    return checksum


class Folder:
    """The blocks of a folder, to change them behind the file system's back."""

    def __init__(self, image: pathlib.Path, path: str):
        self.image = image
        self.path = path
        with open(image, "rb") as file:
            file.seek(1024)
            superblock = file.read(1024)
        self.block_size = 1024 << struct.unpack_from("<I", superblock, 24)[0]
        self.checksums = struct.unpack_from("<I", superblock, 100)[0] & 0x400
        stat = debugfs(image, [f"stat {path}"])

        def field(pattern: str) -> int:
            return int(re.search(pattern, stat)[1], 0)
        self.seed = crc32c(0xffffffff, superblock[104:120])
        self.seed = crc32c(self.seed, struct.pack("<II",
            field(r"Inode: (\d+)"), field(r"Generation: (\d+)")))
        self.indexed = field(r"Flags: (0x[0-9a-f]+)") & 0x1000
        self.count = field(r"Size: (\d+)") // self.block_size
        # where the entries end
        self.end = self.block_size - (12 if self.checksums else 0)
        output = debugfs(image, [f"bmap {path} {i}" for i in range(self.count)])
        self.numbers = [int(line) for line in output.splitlines()
            if line.isdigit()]
        assert len(self.numbers) == self.count

    def read(self, index: int) -> bytearray:
        with open(self.image, "rb") as file:
            file.seek(self.numbers[index] * self.block_size)
            return bytearray(file.read(self.block_size))

    def write(self, index: int, data: bytearray) -> None:
        if self.checksums:
            struct.pack_into("<I", data, self.block_size - 4,
                crc32c(self.seed, data[:self.end]))
        with open(self.image, "r+b") as file:
            file.seek(self.numbers[index] * self.block_size)
            file.write(data)


def first_name(data: bytearray, offset: int = 0) -> str:
    inode, _, length = struct.unpack_from("<IHB", data, offset)
    assert inode != 0
    return data[offset + 8:offset + 8 + length].decode()


def remove_first_entries(image: pathlib.Path, wipe_name: bool) \
        -> tuple[dict, list]:
    """Removes the first file of every block of big, as Linux does it: the entry
    keeps its length. Older kernels also leave the name, newer ones wipe it."""
    folder = Folder(image, "big")
    blocks = range(1, folder.count)
    names = [first_name(folder.read(i)) for i in blocks]
    debugfs(image, [f"rm big/{name}" for name in names], write=True)
    for i in blocks:
        data = folder.read(i)
        inode, length, name_length = struct.unpack_from("<IHB", data)
        assert inode == 0 and length >= 12 and name_length != 0
        if wipe_name:
            data[6:length] = bytes(length - 6)
            folder.write(i, data)
    return ({f"big/{name}": "" for name in BIG if name not in names},
        [f"big/{name}" for name in names])


def first_of_few(image: pathlib.Path, remove: bool) -> tuple[dict, list]:
    folder = Folder(image, "few")
    assert folder.count == 1
    name = first_name(folder.read(0), 24)
    if remove:
        debugfs(image, [f"rm few/{name}"], write=True)
    return {}, [f"few/{name}"]


def hollow_out(image: pathlib.Path, fault: str | None) -> tuple[dict, list]:
    """Empties all blocks of bigempty but the last one, which gets the fault. Its
    files are still there."""
    folder = Folder(image, "bigempty")
    last = folder.count - 1
    if not folder.indexed:
        data = folder.read(0)
        struct.pack_into("<H", data, 16, folder.end - 12)
        folder.write(0, data)
    for i in range(1, folder.count):
        data = folder.read(i)
        length = struct.unpack_from("<H", data, 4)[0]
        if i != last or fault is None:
            struct.pack_into("<IHB", data, 0, 0, folder.end, 0)
        elif fault == "zero-length":
            struct.pack_into("<H", data, 4, 0)
        elif fault == "too-long":
            struct.pack_into("<I", data, 0, 0)
            struct.pack_into("<H", data, length + 4, folder.block_size)
        elif fault == "no-name":
            struct.pack_into("<HB", data, 4, folder.end, 0)
        folder.write(i, data)
    if fault == "hole":
        debugfs(image, [f"punch bigempty {last} {last}"], write=True)
    return {}, []


def fill(image: pathlib.Path) -> tuple[dict, list]:
    """Leaves no free block."""
    def free_blocks() -> int:
        return int(re.search(r"Free blocks: +(\d+)",
            debugfs(image, ["show_super_stats -h"]))[1])
    block_size = Folder(image, "/").block_size
    data = image.with_name("fill")
    # less than what the blocks that list the others need
    data.write_bytes(b"x" * (free_blocks() * 199 // 200 - 20) * block_size)
    debugfs(image, [f"write {data} fill"], write=True)
    data.unlink()
    debugfs(image, ["mkdir filled"], write=True)
    # The last ones fail: "filled" itself grows, too.
    debugfs(image, [f"mkdir filled/{i}" for i in range(free_blocks())],
        write=True, may_fail=True)
    if free_blocks() != 0:
        raise RuntimeError(f"{free_blocks()} blocks are still free")
    return {}, []


def sparse_content(name: str) -> bytes:
    offsets, size = SPARSE[name]
    content = bytearray(size)
    for offset in offsets:
        content[offset:offset + 1024] = b"D" * 1024
    return bytes(content)


def add_sparse(image: pathlib.Path, size: int | None = None) \
        -> tuple[dict, list]:
    data = image.with_name("sparse")
    for name in SPARSE:
        data.write_bytes(sparse_content(name))
        debugfs(image, [f"write {data} {name}"], write=True)
    data.unlink()
    if size is None:
        return {}, []
    return {name: sparse_content(name)[:size].decode() for name in SPARSE}, []


def add_for_reading(image: pathlib.Path) -> tuple[dict, list]:
    # As a boot loader does. Block 0 is no list of blocks.
    with open(image, "r+b") as file:
        file.write(b"\5\0\0\0" * 256)
    return add_sparse(image)


# with blocks of 1 KB, where the first block of the volume is number 1
BACKUPS = [group * 8192 + 1 for group in (3, 5, 7)]


def forget_bitmaps(image: pathlib.Path) -> tuple[dict, list]:
    """mke2fs of today writes the bitmap of a group with a copy of the super
    block; others leave that to the first who uses the group."""
    for block in BACKUPS:
        group = block // 8192
        debugfs(image, [f"set_block_group {group} flags 0x7",
            f"set_block_group {group} checksum calc"], write=True)
    return {}, []


def check_backups(image: pathlib.Path) -> list[str]:
    problems = []
    for block in BACKUPS:
        with open(image, "rb") as file:
            file.seek(block * 1024 + 56)
            if file.read(2) != b"\x53\xef":
                problems.append(f"the super block in {block} is lost")
    if "Block not init" in debugfs(image, ["show_super_stats"]):
        problems.append("not every group was used")
    return problems


def add_huge(image: pathlib.Path) -> tuple[dict, list]:
    data = image.with_name("huge")
    data.write_bytes(b"")
    debugfs(image, [f"write {data} huge",
        f"set_inode_field huge size {4 << 30}"], write=True)
    data.unlink()
    return {}, []


def add_parts(image: pathlib.Path) -> tuple[dict, list]:
    data = image.with_name("data")
    for name, size, hole in (("part", 8192, 1), ("part-end", 3000, 0)):
        data.write_text(LARGE[:size])
        debugfs(image, [f"write {data} {name}", f"punch {name} {hole} {hole}"],
            write=True)
    data.unlink()
    return {}, []


def add_unwritten(image: pathlib.Path) -> tuple[dict, list]:
    # Leaves data in the blocks that the files get.
    data = image.with_name("data")
    data.write_bytes(b"x" * (12 << 20))
    debugfs(image, [f"write {data} old", "rm old"], write=True)
    per_block = Folder(image, "/").block_size
    # name: bytes of data, end of the blocks, size
    for name, written, end, size in (("inside", 8192, 65536, 65536),
            ("shorter", 8192, 65536, 65536), ("behind", 6000, 65536, 6000),
            ("behind2", 6000, 65536, 6000), ("nothing", 0, 65536, 0),
            # the free blocks start behind this one
            ("last", 8192, 65536, 65536)):
        data.write_bytes(b"D" * written)
        first = (written + per_block - 1) // per_block
        debugfs(image, [f"write {data} {name}",
            f"fallocate {name} {first} {end // per_block - 1}",
            f"set_inode_field {name} size {size}"], write=True)
        if "Uninit" not in debugfs(image, [f"dump_extents {name}"]):
            raise RuntimeError(f"debugfs left no unwritten blocks in {name}")
    data.unlink()
    return {}, []


# Each returns more files that must be there and names that must be gone.
def add_long_links(image: pathlib.Path) -> tuple[dict, list]:
    targets = {"fits": "./" * 511 + "f", "one-more": "./" * 511 + "/g",
        "cut": "./" * 511 + "g" + "x" * 3000}
    assert [len(target) for target in targets.values()] == [1023, 1024, 4023]
    debugfs(image, [f"symlink {name} {target}"
        for name, target in targets.items()], write=True)
    return {}, []


PREPARE = {
    "link-long": add_long_links,
    "dead-first": lambda image: remove_first_entries(image, False),
    "dead-first-no-name": lambda image: remove_first_entries(image, True),
    "first-split": lambda image: first_of_few(image, True),
    "first-split-own": lambda image: first_of_few(image, False),
    "disk-full": fill,
    "holes": add_sparse,
    "holes-truncate": functools.partial(add_sparse, size=40000),
    "holes-grow": add_sparse,
    "holes-read": add_for_reading,
    "uninit": forget_bitmaps,
    "holes-write": add_sparse,
    "holes-page": add_parts,
    "unwritten": add_unwritten,
    "hole-huge": add_huge,
    "hollow": lambda image: hollow_out(image, None),
    **{f"hollow-{fault}": functools.partial(hollow_out, fault=fault)
        for fault in ("zero-length", "too-long", "no-name", "hole")},
}


def check_times(image: pathlib.Path) -> list[str]:
    problems = []
    for folder in ("/", "p1", "p2", "full", "a"):
        stat = debugfs(image, [f"stat {folder}"])
        problems += [f"{folder} keeps its old {field}"
            for field in ("mtime", "ctime")
            if re.search(rf"^ *{field}: .* 2020$", stat, re.MULTILINE)]
    return problems


def check_copies(folder: pathlib.Path, contents: dict[str, bytes]) -> list[str]:
    """What the shell read, and copied out of the volume."""
    return [f"{name} reads as other content"
        for name, content in contents.items()
        if (folder / name).read_bytes() != content]


# #pragma mark -


def missing() -> str | None:
    """Why the group cannot run here, or None."""
    tools = [t for t in TOOLS if shutil.which(t) is None]
    if tools:
        return ", ".join(tools) + " not found (package e2fsprogs)"
    return None


def make_files(base: pathlib.Path) -> None:
    files = {"src/f1": "f1", "src/sub/inner": "inner", "full/x": "x",
        "full/y/z": "z", "a/b/c/deep": "deep", "a/f": "af", "p2/other": "o",
        "f": "f", "g": "g", "h1": "h"}
    for folder in ("empty", "p1/d1", "p1/d2", "p2/empty", "emptysub/only"):
        (base / folder).mkdir(parents=True)
    # large enough for an index (HTree)
    for folder in ("big", "bigempty"):
        files.update({f"{folder}/{name}": "" for name in BIG})
    files.update({f"wide/{name}": "" for name in WIDE})
    files.update({f"few/{name}": "" for name in BIG[:10]})
    files.update({f"same/{name}": str(i) for i, name in enumerate(SAME_HASH)})
    files.update({f"tight/{name}": str(i)
        for i, name in enumerate(SAME_HASH[:3])})
    files.update({f"tight/{name}": "" for name in TINY})
    for name, content in files.items():
        path = base / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
    os.link(base / "h1", base / "h2")
    os.mkfifo(base / "fifo")
    os.symlink("f", base / "link")


def make_volume(work: pathlib.Path, volume: str) -> None:
    image = work / f"{volume}.img"
    options = f"hash_seed={HASH_SEED}"
    if "sparse_super2" in "".join(LARGE_VOLUMES.get(volume, [])):
        options += ",num_backup_sb=0"
    subprocess.run(["mke2fs", "-q", "-F", *(VOLUMES | LARGE_VOLUMES)[volume],
        "-E", options, "-d", str(work / "base"), str(image),
        SIZES.get(volume, "24M")], check=True, capture_output=True,
        timeout=TIMEOUT)
    # -D makes the indexes: mke2fs does not. It exits 1: it changed something.
    process = subprocess.run(["e2fsck", "-fyD", str(image)],
        capture_output=True, timeout=TIMEOUT)
    if process.returncode > 1:
        raise RuntimeError(f"e2fsck -D: exit status {process.returncode}")


def with_mount_point(command: str) -> str:
    name, *arguments = command.split()
    if name in ("rename", "rmdir", "unlink"):
        arguments = [f"/myfs/{a}" for a in arguments]
    return " ".join([name, *arguments])


def session(binary: pathlib.Path, image: pathlib.Path, log_path: pathlib.Path,
        env: dict, commands: list) -> list[str]:
    """As fssh_session() in host-tests.py, but the status has to be exact."""
    problems = []
    seen = set()
    command_read, command_write = os.pipe()
    reply_read, reply_write = os.pipe()
    with open(log_path, "w") as log:
        process = subprocess.Popen(["bash", "-c",
            f'exec "$@" 3<&{command_read} 4>&{reply_write}', "bash",
            str(binary), "-n", str(image)], env=env, stdin=subprocess.DEVNULL,
            stdout=log, stderr=subprocess.STDOUT,
            pass_fds=(command_read, reply_write))
    os.close(command_read)
    os.close(reply_write)
    replies = os.fdopen(reply_read, "rb", buffering=0)
    try:
        for command, expected in [*commands, ("quit", 0)]:
            os.write(command_write, with_mount_point(command).encode() + b"\n")
            reply = b""
            while not reply.endswith(b"\n"):
                ready, _, _ = select.select([replies], [], [], TIMEOUT)
                if not ready:
                    raise TimeoutError(f"'{command}' hangs")
                byte = replies.read(1)
                if not byte:
                    raise BrokenPipeError(f"ext2_shell stopped at '{command}'")
                reply += byte
            status = int(reply)
            seen.add(abs(status))
            if status == expected or (expected == ANY_ERROR and status != 0) \
                or (isinstance(expected, tuple) and status in expected):
                continue
            problems.append(f"'{command}': {os.strerror(abs(status))}")
    except (BrokenPipeError, TimeoutError) as error:
        problems.append(str(error))
        if isinstance(error, TimeoutError):
            process.kill()
    finally:
        os.close(command_write)
        replies.close()
        try:
            process.wait(TIMEOUT)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
            problems.append("ext2_shell does not quit")
    problems += [f"'{os.strerror(value)}' never came up"
        for value in {v for _, expected in commands
            if isinstance(expected, tuple) for v in expected} - seen]
    if process.returncode != 0:
        problems.append(f"exit status {process.returncode}")
    output = log_path.read_text(errors="replace")
    problems += sorted(set(re.findall(
        r"ERROR: \w+Sanitizer: \S+|\S+ runtime error: .*", output)))
    return problems


def run_case(binary: pathlib.Path, work: pathlib.Path, env: dict, volume: str,
        name: str) -> list[str]:
    commands, present, gone = CASES[name]
    folder = work / f"{volume}-{name}"
    files = folder / "files"
    files.mkdir(parents=True)
    image = folder / "volume.img"
    subprocess.run(["cp", "--sparse=always", str(work / f"{volume}.img"),
        str(image)], check=True, timeout=TIMEOUT)
    if name in DAMAGE:
        debugfs(image, DAMAGE[name], write=True)
    if name in PREPARE:
        more, no_more = PREPARE[name](image)
        present = present | more
        gone = gone + no_more
    if name == "first-split-own":
        first = no_more[0].split("/")[1]
        commands = [(c.replace("@first@", first), e) for c, e in commands]
    commands = [(c.replace("@work@", str(work)).replace("@case@", str(folder)),
        e) for c, e in commands]

    problems = []
    first = 0
    ends = [i for i, command in enumerate(commands) if command == REMOUNT]
    for end in [*ends, len(commands)]:
        if not problems:
            problems = session(binary, image, folder / f"log{first}.txt", env,
                commands[first:end])
        first = end + 1

    if name == "times":
        problems += check_times(image)
    if name == "holes-read" and not problems:
        problems += check_copies(folder,
            {file: sparse_content(file) for file in SPARSE})
    if name == "uninit":
        problems += check_backups(image)
    if name in REPAIR:
        debugfs(image, REPAIR[name], write=True, may_fail=True)
    check = subprocess.run(["e2fsck", "-fn", str(image)], capture_output=True,
        text=True, timeout=TIMEOUT)
    (folder / "e2fsck.txt").write_text(check.stdout)
    # The files of a hollow folder are lost anyway.
    if check.returncode != 0 and not name.startswith("hollow"):
        problems += [f"e2fsck: {line}" for line in check.stdout.splitlines()
            if line.endswith("? no")][:5] or ["e2fsck finds errors"]

    subprocess.run(["debugfs", "-R", f"rdump / {files}", str(image)],
        capture_output=True, timeout=TIMEOUT)
    for path, content in present.items():
        if not (files / path).exists():
            problems.append(f"{path} is lost")
        elif content is not None and (files / path).read_text() != content:
            problems.append(f"{path} has other content")
    problems += [f"{path} is still there" for path in gone
        if os.path.lexists(files / path)]
    if not problems:
        shutil.rmtree(folder)
    return problems


def run(binary: pathlib.Path, work: pathlib.Path, env: dict,
        workers: int) -> tuple[int, list[str]]:
    """Returns (cases run, problems)."""
    if work.exists():
        shutil.rmtree(work)
    (work / "base").mkdir(parents=True)
    make_files(work / "base")
    (work / "large").write_text(LARGE)
    (work / "long").write_text(LONG)
    workers = min(workers, 8)
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        list(pool.map(lambda volume: make_volume(work, volume),
            VOLUMES | LARGE_VOLUMES))
        cases = [(volume, name) for name in CASES
            for volume in ONLY_ON.get(name, VOLUMES)]
        results = pool.map(lambda case: run_case(binary, work, env, *case),
            cases)
        problems = [f"{name} on {volume}: " + "; ".join(found)
            for (volume, name), found in zip(cases, results) if found]
    return len(cases), problems
