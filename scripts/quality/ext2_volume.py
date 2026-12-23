# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The ext2 group of host-tests.py: every way a rename, rmdir or unlink can go.

It builds the ext2 file system with R5's copies laid over the Haiku files, and
fs_shell around it, as bfs_shell is built. Each case starts from a fresh volume
that mke2fs made, runs a few system calls and checks their status, and then
Linux's own tools judge the volume: e2fsck may not find anything wrong, and
debugfs reads the files back.
"""
from __future__ import annotations

import concurrent.futures
import errno
import os
import pathlib
import re
import select
import shutil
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
}

# Kernel headers fs_shell stands in for: ext2_host.h has what they declare.
WRAPPED_HEADERS = """ByteOrder.h KernelExport.h NodeMonitor.h OS.h SupportDefs.h
    debug.h fs_cache.h fs_info.h fs_interface.h fs_volume.h io_requests.h
    kernel.h lock.h util/AutoLock.h util/DoublyLinkedList.h
    util/kernel_cpp.h""".split()

BIG = [f"a_rather_long_file_name_{i:04d}" for i in range(400)]
ANY_ERROR = -1

# Name: (system calls and the errno they must give, files that must be there
# with their content (None: any), names that must be gone).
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
        ("rename f p2/f", 0)],
        {"src/f1": "f1", "p2/f": "f"},
        ["p2/n", "p2/m"]),
    "link-many": ([("rmdir p1/d1", 0),
        ("rename p1/d2 d2", 0),
        ("rename f p1/f", 0)],
        {"d2": None, "p1/f": "f"},
        ["p1/d1"]),
    "link-too-high": ([("rmdir empty", 0)],
        {},
        ["empty"]),
}

# Damage the volume first, with debugfs. e2fsck has nothing to say about these,
# except where the case repairs it.
DAMAGE = {
    # the move fails halfway: the empty directory it replaced has to stay
    "abort": ["unlink src/.."],
    "parent-loop": ["unlink a/b/c/..", "link a/b/c a/b/c/.."],
    "link-limit": ["set_inode_field p2 links_count 65000"],
    "link-many": ["set_inode_field p1 links_count 1"],
    "link-too-high": ["set_inode_field empty links_count 5"],
}
REPAIRED = ["link-too-high"]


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
    for name, content in files.items():
        path = base / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
    os.link(base / "h1", base / "h2")
    os.mkfifo(base / "fifo")
    os.symlink("f", base / "link")


def make_volume(work: pathlib.Path, volume: str) -> None:
    image = work / f"{volume}.img"
    subprocess.run(["mke2fs", "-q", "-F", *VOLUMES[volume], "-d",
        str(work / "base"), str(image), "24M"], check=True,
        capture_output=True, timeout=TIMEOUT)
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
            if status == expected or (expected == ANY_ERROR and status != 0):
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
    shutil.copy(work / f"{volume}.img", image)
    for request in DAMAGE.get(name, []):
        subprocess.run(["debugfs", "-w", "-R", request, str(image)],
            check=True, capture_output=True, timeout=TIMEOUT)

    problems = session(binary, image, folder / "log.txt", env, commands)

    check = subprocess.run(["e2fsck", "-fn", str(image)], capture_output=True,
        text=True, timeout=TIMEOUT)
    (folder / "e2fsck.txt").write_text(check.stdout)
    if check.returncode != 0 and (name not in DAMAGE or name in REPAIRED):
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
    workers = min(workers, 8)
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        list(pool.map(lambda volume: make_volume(work, volume), VOLUMES))
        cases = [(volume, name) for name in CASES for volume in VOLUMES]
        results = pool.map(lambda case: run_case(binary, work, env, *case),
            cases)
        problems = [f"{name} on {volume}: " + "; ".join(found)
            for (volume, name), found in zip(cases, results) if found]
    return len(cases), problems
