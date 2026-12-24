# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""What sync(), fsync() and the unmount of ext2 leave on the disk (part of the
bfs group of host-tests.py, #5943).

Each case changes a new volume in ext2_shell with the commands of ext2-sync.cpp.
Then e2fsck has to find nothing, and a new mount has to find every change. The
cases with r5stop end without an unmount: what was synced has to be there.
"""
from __future__ import annotations

import pathlib
import subprocess

VOLUMES = {
    "ext4": ["-O", "^metadata_csum"],
    "ext3, no extents": ["-O", "^metadata_csum,^extents,^64bit"],
    "ext4, no journal": ["-O", "^metadata_csum,^has_journal"],
}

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
]


def check(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        tag: str, options: list[str], case: tuple) -> list[str]:
    _, commands, end, after = case
    image = work / "volume.img"
    # The files of r5leaf have to need the blocks that were freed.
    megabytes = 16 if commands[0] == LEAF[0] else 64
    with open(image, "wb") as file:
        # not zeros, to see when a file shows what the disk held
        file.write(b"Z" * (megabytes * 1024 * 1024))
    subprocess.run(["mkfs.ext4", "-q", "-F", *options, image.name], cwd=work,
        env=env, check=True, capture_output=True)

    problems, output = host.fssh_session(binary, work, env, f"{tag}-1",
        [(command, False) for command in [*commands, end]])
    # r5stop has no answer.
    problems = [p for p in problems if "'r5stop'" not in p]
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
    return said


def run(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        result) -> None:
    for volume, (kind, options) in enumerate(VOLUMES.items()):
        for number, case in enumerate(CASES):
            label = f"ext2, sync: {kind}: {case[0]}"
            print(f"== {label}")
            said = check(host, binary, work, env, f"sync-{volume}-{number}",
                options, case)
            if said:
                result.fail(f"{label}: " + "; ".join(said),
                    "sync(), fsync() and the unmount write every transaction, "
                    "and a new block has no old contents in the block cache "
                    "(docs/KERNEL.md, \"The log of ext2\"); the logs are in "
                    "generated/quality/cut-ext2/run")
            else:
                result.passed.append(label)
