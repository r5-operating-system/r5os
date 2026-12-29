# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Symlinks on NTFS with a target that is too long for a path in R5.

Used by removed_pages.py, which builds the ntfs_shell. The driver makes no
symlinks, so this makes the kind that other systems leave there (Interix): a
file with the attribute "system" that starts with IntxLNK and has the target
in UTF-16 after that.

A path has 1023 characters. libntfs is built with the PATH_MAX of the host
here, 4096, so a longer target comes back from the driver as well. In R5 that is
1024, and libntfs itself refuses a target of 1024 characters.
"""

import os
import pathlib
import struct

DOTS = "./" * 511
TARGETS = {"fits": DOTS + "f", "one-more": DOTS + "/g",
    "cut": DOTS + "g" + "x" * 3000}
assert [len(target) for target in TARGETS.values()] == [1023, 1024, 4023]
RIGHT = "the right file\n"

MFT_RECORD = 1024
STANDARD_INFORMATION = 0x10
FILE_NAME = 0x30
ATTRIBUTES_AT = 0x20
SYSTEM = 0x4


def make_system_file(image: pathlib.Path, name: str) -> None:
    """Sets the attribute in the record of the file. It is in the first of the
    two sectors, away from the bytes that check them."""
    data = bytearray(image.read_bytes())
    wanted = name.encode("utf-16-le")
    found = 0
    for record in range(0, len(data) - MFT_RECORD, MFT_RECORD):
        if data[record:record + 4] != b"FILE":
            continue
        at = record + struct.unpack_from("<H", data, record + 0x14)[0]
        flags_at = None
        while at < record + MFT_RECORD - 24:
            kind, length = struct.unpack_from("<II", data, at)
            if kind == 0xffffffff or length == 0:
                break
            value = at + struct.unpack_from("<H", data, at + 0x14)[0]
            if kind == STANDARD_INFORMATION:
                flags_at = value + ATTRIBUTES_AT
            elif kind == FILE_NAME and flags_at is not None \
                    and data[value + 0x42:value + 0x42 + 2 * data[value + 0x40]] \
                        == wanted:
                flags = struct.unpack_from("<I", data, flags_at)[0]
                struct.pack_into("<I", data, flags_at, flags | SYSTEM)
                found += 1
            at += length
    if found != 1:
        raise RuntimeError(f"{name}: {found} records with that name")
    image.write_bytes(data)


def run(host, binary: pathlib.Path, work: pathlib.Path, env: dict,
        result) -> None:
    label = "ntfs: symlinks with a long target"
    print(f"== {label}")
    # Only a wrong path leads to one of these.
    (work / "text").write_text(RIGHT)
    (work / "wrong").write_text("the wrong file\n")
    commands = [("cp :text /myfs/f", False), ("cp :wrong /myfs/g", False)]
    for name, target in TARGETS.items():
        (work / f"{name}.intx").write_bytes(b"IntxLNK\1"
            + target.encode("utf-16-le"))
        commands.append((f"cp :{name}.intx /myfs/{name}", False))
    problems, output = host.fssh_session(binary, work, env, "links-make",
        [*commands, ("sync", False), ("quit", False)])
    if not problems:
        for name in TARGETS:
            make_system_file(work / "volume.img", name)

        for name in TARGETS:
            copy = work / f"copy-{name}"
            if copy.is_symlink() or copy.exists():
                copy.unlink()
            fits = name == "fits"
            found, output = host.fssh_session(binary, work, env,
                f"links-{name}", [
                    # (without -n it reads as much as the link is long)
                    (f"cat -n {len(RIGHT)} /myfs/{name}", not fits),
                    (f"cp -d /myfs/{name} :{copy.name}", not fits),
                    (f"ls /myfs/{name}", False), ("quit", False)])
            problems += [f"{name}: {problem}" for problem in found]
            if fits:
                if RIGHT not in output:
                    problems.append(f"{name} did not lead to the file")
                if not copy.is_symlink() \
                        or os.readlink(copy) != TARGETS[name]:
                    problems.append(f"the copy of {name} has another target")
                if f"-> {TARGETS[name]}" not in output:
                    problems.append(f"ls does not show the target of {name}")
            else:
                if "the wrong file" in output:
                    problems.append(f"{name} led to another file")
                if copy.is_symlink() or copy.exists():
                    problems.append(f"{name} was copied")
                if output.lower().count("too long") < 3:
                    problems.append(f"{name}: not every command says that it "
                        "is too long")
        # not a link, but the VFS asks for its target
        found, output = host.fssh_session(binary, work, env, "links-none",
            [("r5nolink /myfs/f", True), ("quit", False)])
        problems += found
    if problems:
        print(output.rstrip()[-3000:])
        result.fail(f"{label}: " + "; ".join(problems[:6]),
            "a target of B_PATH_NAME_LENGTH or more is B_NAME_TOO_LONG, and "
            "ntfs_fuse_readlink() returns its error; the logs are in "
            "generated/quality/cut-ntfs/run")
    else:
        result.passed.append(label)
