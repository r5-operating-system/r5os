# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Old pages of a file that was cut (part of the bfs group of host-tests.py).

BFS, FAT, ext2 and NTFS each run in fs_shell, with removed-pages.cpp as the page
writer: it still has the old pages of a file when the file gets shorter. The
new data has to be in the file at the end, in every way a file can be cut, and
the file system may not hold a lock while it waits that writing a page needs.
The same goes for fsync() and sync(), which write the pages themselves.
"""
from __future__ import annotations

import pathlib
import re
import shutil
import subprocess

import ext2_sync
import ntfs_links

QUALITY = pathlib.Path(__file__).resolve().parent
ROOT = QUALITY.parents[1]
FILE_SYSTEMS = pathlib.Path("src/add-ons/kernel/file_systems")

# The calls of fs_shell that go through removed-pages.cpp.
WRAPPED_CALLS = """file_cache_set_size file_cache_write file_cache_sync
    file_cache_wait_for_removed_pages create_sem delete_sem acquire_sem
    acquire_sem_etc release_sem release_sem_etc find_thread
    geteuid check_access_permissions
    read_pos write_pos readv_pos writev_pos block_cache_get_writable
    block_cache_get_empty block_cache_discard cache_end_transaction
    cache_start_sub_transaction cache_next_block_in_transaction
    block_cache_get_writable_etc new_vnode publish_vnode
    put_vnode file_cache_create entry_cache_add ioctl""".split()

# haiku/src/add-ons/kernel/file_systems/fat/JamCommon
FAT_SOURCES = """bsd/fs/msdosfs/msdosfs_iconv.c bsd/fs/msdosfs/msdosfs_conv.c
    bsd/fs/msdosfs/msdosfs_denode.c bsd/fs/msdosfs/msdosfs_fat.c
    bsd/fs/msdosfs/msdosfs_lookup.c bsd/fs/msdosfs/msdosfs_vfsops.c
    bsd/fs/msdosfs/msdosfs_vnops.c bsd/kern/kern_lock.c bsd/kern/subr_clock.c
    bsd/kern/subr_fattime.c bsd/kern/vfs_bio.c bsd/kern/vfs_cache.c
    bsd/kern/vfs_hash.c bsd/kern/vfs_subr.c bsd/kern/vfs_vnops.c
    bsd/libkern/iconv.c encodings.cpp encodings_bsd.cpp kernel_interface.cpp
    mkdos.cpp support.cpp vcache.cpp""".split()

# Kernel headers of ext2 and NTFS that removed_pages_kernel.h replaces.
KERNEL_HEADERS = """ByteOrder.h Drivers.h KernelExport.h NodeMonitor.h OS.h SupportDefs.h
    debug.h file_cache.h fs_cache.h fs_info.h fs_interface.h fs_volume.h
    io_requests.h kernel.h lock.h util/AutoLock.h util/DoublyLinkedList.h
    util/kernel_cpp.h StorageDefs.h vfs.h""".split()

# (how the file is cut, its size after that): removed-pages.cpp
CUTS = [("open", 0), ("create", 0), ("size", 0), ("size", 4096), ("size", 5000)]
UNDO = [("undo", 4096), ("behind", 4096), ("after", 4096)]
# The first attribute of a file: this locks the file itself in the transaction.
FIRST_ATTRIBUTE = [("first", 0), ("error", 0)]
# Something that is made in a transaction which is aborted, while the page writer
# still has its node; and the locks while something is made.
ABORTED = [("-", "link", 0), ("-", "publish", 0), ("-", "second", 0),
    ("-", "nocache", 0),
    ("R5:data", "aborted", 0), ("R5:data", "late", 0),
    ("R5:data", "writer", 0), ("R5:data", "rename", 0)]
TIMES = ("times", 5000)
LINK = ("link", 4096)
DENIED = ("denied", 0)
SYNC = [("fsync", 0), ("sync", 0)]
# Zeros for a larger size, while another thread uses the file. The size is the
# one before; it is no whole number of pages.
GAP = [("gap", 5000), ("gapcut", 5000)]
# Writes and zeros that fail or stop early.
APPEND = [(how, 10) for how in ("append", "half", "zeros", "zeroswrite")]
DISK = {"fat": [("disk", 0), ("disksize", 0), ("diskgrow", 10)],
    "ext2": [("diskkept", 0), ("disksizekept", 0), ("diskgrow", 10)]}


def stage(name: str, folder: pathlib.Path) -> dict[str, str]:
    """The file system as the build has it: R5's copies over the Haiku files."""
    source = folder / "source"
    shutil.copytree(ROOT / "haiku" / FILE_SYSTEMS / name, source)
    origin = {str(source / f.relative_to(ROOT / "haiku" / FILE_SYSTEMS / name)):
        str(f.relative_to(ROOT))
        for f in (ROOT / "haiku" / FILE_SYSTEMS / name).rglob("*")}
    for overlay in ("rest", "kernel"):
        base = ROOT / "distro" / overlay / FILE_SYSTEMS / name
        for file in base.rglob("*"):
            if file.is_file():
                target = source / file.relative_to(base)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(file, target)
                origin[str(target)] = str(file.relative_to(ROOT))
    return origin


def compile_fat(host, folder: pathlib.Path, cc: str, cxx: str) -> list:
    tree = folder.parent / "bfs" / "tree"
    h = tree / "headers"
    source = folder / "source"
    includes = [f"-I{p}" for p in (source, source / "bsd", h / "build",
        h / "build/os", h / "build/os/support", h / "private/shared",
        h / "private/storage", h / "private/file_systems",
        h / "private/fs_shell", tree / "src/tools/fs_shell")]
    flags = ["-c", "-O1", "-g", "-fno-omit-frame-pointer",
        "-fsanitize=address", "-w", "-DFS_SHELL=1",
        "-DHAIKU_BUILD_COMPATIBILITY_H", "-D__STRICT_ANSI__",
        *(f"-D{d}" for d in host.HOST_DEFINES), *includes]
    jobs = []
    for name in FAT_SOURCES:
        file = source / name
        # The two guards keep C++ headers out of the C files.
        compiler = [cxx, "-std=gnu++11", "-fno-rtti"] if file.suffix == ".cpp" \
            else [cc, "-std=gnu11", "-D_FSSH_AUTO_LOCKER_H=1",
                "-D_FSSH_STACK_H=1"]
        jobs.append((compiler + flags + [str(file),
            "-o", str(folder / "obj" / f"{file.stem}.o")], folder, str(file)))
    return jobs


def write_stand_ins(folder: pathlib.Path, names: list[str],
        text: str) -> pathlib.Path:
    for name in names:
        header = folder / name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.write_text(text)
    return folder


def kernel_flags(host, folder: pathlib.Path) -> tuple[list[str], list[str]]:
    """Flags for a file system that was not made for fs_shell.

    Without AddressSanitizer: Volume::Unmount() of ext2 reads the root inode
    after it is gone, which would end every case here.
    """
    tree = folder.parent / "bfs" / "tree"
    h = tree / "headers"
    stand_ins = write_stand_ins(folder / "headers", KERNEL_HEADERS,
        '#include "removed_pages_kernel.h"\n')
    includes = [f"-I{p}" for p in (stand_ins, stand_ins / "util",
        folder / "source", tree / FILE_SYSTEMS / "shared",
        h / "private/file_systems", QUALITY, h / "build", h / "build/os",
        h / "build/os/support", h / "private/fs_shell", h / "private/shared",
        h / "private/storage", h / "private", tree / "src/tools/fs_shell")]
    return ["-c", "-O1", "-g", "-w", "-DFS_SHELL=1",
        "-DHAIKU_BUILD_COMPATIBILITY_H", "-D__STRICT_ANSI__",
        *(f"-D{d}" for d in host.HOST_DEFINES),
        "-include", "removed_pages_kernel.h"], includes


KERNEL_CXX = ["-std=gnu++17", "-fno-rtti", "-fpermissive"]


def compile_ext2(host, folder: pathlib.Path, cc: str, cxx: str) -> list:
    tree = folder.parent / "bfs" / "tree"
    shared = tree / FILE_SYSTEMS / "shared"
    flags, includes = kernel_flags(host, folder)
    for name in ("VectorSet", "Vector", "MallocFreeAllocator", "Constructor",
            "KernelUtilsOrder", "TypeOperation"):
        shutil.copy2(tree / "headers/private/kernel/util" / f"{name}.h",
            folder / "headers" / "util")
    files = [f for f in sorted((folder / "source").glob("*.cpp"))
        # the program that made the table
        if f.name != "crc_table.cpp"]
    files += [shared / f"{n}.cpp" for n in ("DeviceOpener", "crc32",
        "CRCTable")]
    return [([cxx, *KERNEL_CXX, *flags, *includes, str(file),
        "-o", str(folder / "obj" / f"{file.stem}.o")], folder, str(file))
        for file in files]


def compile_ntfs(host, folder: pathlib.Path, cc: str, cxx: str) -> list:
    tree = folder.parent / "bfs" / "tree"
    source = folder / "source"
    flags, includes = kernel_flags(host, folder)
    ntfs = ["-DHAVE_CONFIG_H=1", "-D__HAIKU__", "-Ulinux", f"-I{source / 'libntfs'}",
        f"-I{source / 'utils'}"]
    c_flags = ["-std=gnu11", "-D_FSSH_AUTO_LOCKER_H=1", "-D_FSSH_STACK_H=1",
        # as in the Jamfile
        "-Wno-error=incompatible-pointer-types"]
    host_headers = write_stand_ins(folder / "libntfs-headers",
        ["Drivers.h", "KernelExport.h"], "")
    files = [([cxx, *KERNEL_CXX, *flags, *ntfs, *includes],
            source / "kernel_interface.cpp"),
        ([cc, *c_flags, *flags, *ntfs, *includes], source / "lowntfs.c"),
        ([cxx, *KERNEL_CXX, *flags, *includes],
            tree / FILE_SYSTEMS / "shared" / "DeviceOpener.cpp")]
    files += [([cc, "-c", "-O1", "-g", "-w", "-std=gnu11", "-D_GNU_SOURCE",
            "-include", "removed_pages_libntfs.h", f"-I{QUALITY}",
            f"-I{host_headers}", *ntfs, f"-I{source}"], file)
        for part in ("libntfs", "utils")
        for file in sorted((source / part).glob("*.c"))
        # not in the Jamfile either
        if file.name not in ("win32_io.c", "ioctl.c")]
    return [([*command, str(file), "-o",
        str(folder / "obj" / f"{file.stem}.o")], folder, str(file))
        for command, file in files]


def build_shell(host, build: pathlib.Path, name: str, cc: str, cxx: str,
        workers: int, result) -> pathlib.Path | None:
    """A shell for one file system. Needs what build_bfs() left behind."""
    folder = build / f"cut-{name}"
    host.clean(folder)
    (folder / "obj").mkdir(parents=True)
    bfs = build / "bfs"
    h = bfs / "tree" / "headers"
    test = QUALITY / "removed-pages.cpp"
    origin = {}
    jobs = [([cxx, "-c", *host.SANITIZE, "-Wno-multichar", "-std=gnu++11",
        "-DFS_SHELL=1", "-DHAIKU_BUILD_COMPATIBILITY_H", "-D__STRICT_ANSI__",
        *(f"-D{d}" for d in host.HOST_DEFINES),
        *host.warning_flags(False, False),
        *(f"-I{p}" for p in (h / "build", h / "build/os", h / "build/os/kernel",
            h / "build/os/storage", h / "build/os/support",
            h / "private/fs_shell", h / "private/shared",
            h / "private/file_systems", bfs / "tree/src/tools/fs_shell")),
        str(test), "-o", str(folder / "obj" / "removed-pages.o")], folder,
        str(test.relative_to(ROOT)))]
    parts = [*(bfs / "obj").glob("fs_*.o"), *(bfs / "obj").glob("libroot_*.o")]
    if name == "bfs":
        parts += (bfs / "obj").glob("bfs_*.o")
    else:
        if name == "ext2":
            more_tests = QUALITY / "ext2-sync.cpp"
            command, *_ = jobs[0]
            jobs.append(([*command[:-3], str(more_tests), "-o",
                str(folder / "obj" / "ext2-sync.o")], folder,
                str(more_tests.relative_to(ROOT))))
        origin = stage(name, folder)
        compile_one = {"fat": compile_fat, "ext2": compile_ext2,
            "ntfs": compile_ntfs}[name]
        jobs += compile_one(host, folder, cc, cxx)
        more = bfs / "tree/src/tools/fs_shell/fssh_additional_commands.cpp"
        jobs.append(([cxx, "-c", "-g", "-fsanitize=address", "-std=gnu++11",
            "-D__STRICT_ANSI__", f"-I{h / 'private/fs_shell'}",
            f"-I{h / 'build'}", f"-I{h / 'build/os'}",
            f"-I{h / 'build/os/support'}",
            *(f"-D{d}" for d in host.HOST_DEFINES), "-DFS_SHELL=1",
            "-DHAIKU_BUILD_COMPATIBILITY_H", str(more),
            "-o", str(folder / "obj" / "more.o")], folder, str(more)))
    print(f"== {name}, removed pages: compiling {len(jobs)} files")
    if not host.compile_all(jobs, result, lambda p: origin.get(p, p), workers):
        return None
    binary = folder / f"{name}_shell"
    parts += (folder / "obj").glob("*.o")
    wraps = ",".join(f"--wrap=fssh_{call}" for call in WRAPPED_CALLS)
    if name == "ntfs":
        wraps += ",--wrap=ntfs_fuse_getstat"
    if name == "ext2":
        wraps += "".join(f",--wrap={call}" for call in ext2_sync.WRAPPED_CALLS)
    if name == "bfs":
        wraps += ",--wrap=_ZN7Journal6UnlockEP11Transactionb"
    status, output = host.run_compile([cxx, *host.SANITIZE,
        *sorted(str(p) for p in parts), f"-Wl,{wraps}", "-o", str(binary),
        "-lpthread"], folder)
    if status != 0:
        print(output)
        result.fail(f"link {name}_shell", "see the linker error above")
        return None
    return binary


def make_volume(host, name: str, binary: pathlib.Path, work: pathlib.Path,
        env: dict) -> str | None:
    """Returns what went wrong, or None."""
    with open(work / "volume.img", "wb") as image:
        # not zeros, to see when a file shows what the disk held
        image.write(b"Z" * (64 * 1024 * 1024))
    command = [str(binary), "--initialize", "volume.img", "R5TEST"]
    if name == "bfs":
        command.append("block_size 2048")
    elif name == "ext2":
        command = ["mkfs.ext4", "-q", "-F", "-E",
            "nodiscard,lazy_itable_init=0", "-O", "^metadata_csum",
            "volume.img"]
    process = subprocess.run(command, cwd=work, env=env, capture_output=True,
        text=True, timeout=host.BFS_TIMEOUT)
    if process.returncode != 0:
        return process.stdout + process.stderr
    return None


def run(host, build: pathlib.Path, cc: str, cxx: str, workers: int,
        result) -> None:
    for name in ("bfs", "fat", "ext2", "ntfs"):
        folder = ROOT / "haiku" / FILE_SYSTEMS / name
        if not folder.is_dir():
            print(f"== {name}, removed pages: {folder.relative_to(ROOT)} is "
                "not in this tree, skipped")
            continue
        if name == "ext2" and (shutil.which("mkfs.ext4") is None
                or shutil.which("e2fsck") is None
                or shutil.which("debugfs") is None):
            print("== ext2, removed pages: no e2fsprogs, skipped")
            continue
        binary = build_shell(host, build, name, cc, cxx, workers, result)
        if binary is None:
            continue
        work = build / f"cut-{name}" / "run"
        work.mkdir()
        env = host.sanitizer_env(build)
        if name != "bfs":
            # This is about the order of things. Old leaks and undefined
            # behaviour in these two are not looked for here.
            env["ASAN_OPTIONS"] = "detect_leaks=0:" \
                "detect_stack_use_after_return=1"
        error = make_volume(host, name, binary, work, env)
        if error is not None:
            print(error)
            result.fail(f"{name}, removed pages: no volume", "see above")
            continue

        # ext2 and NTFS leave a file as long as it was made when a write fails.
        cases = [("-", *cut) for cut in [*CUTS, TIMES, DENIED, *SYNC]]
        if name == "ntfs":
            # Its create() never cuts a file.
            cases.remove(("-", "create", 0))
        if name != "fat":
            cases.append(("-", *LINK))
        if name in ("bfs", "fat"):
            cases += [("-", *undo) for undo in UNDO]
        if name != "ntfs":
            # NTFS keeps how far a file is written, and writes no zeros here.
            cases += [("-", *gap) for gap in GAP]
            cases += [("-", *append) for append in APPEND]
        cases += [("-", *disk) for disk in DISK.get(name, [])]
        if name == "bfs":
            cases += [("R5:data", *cut) for cut in [("open", 0), ("create", 0),
                *UNDO, *FIRST_ATTRIBUTE]]
            cases += ABORTED
        for number, (attribute, how, size) in enumerate(cases):
            what = "attribute" if attribute != "-" else "file"
            label = f"{name}, removed pages: {what}, {how}, {size} bytes left"
            print(f"== {label}")
            checks = [("checkfs", False)] if name == "bfs" else []
            problems, output = host.fssh_session(binary, work, env,
                f"{number}-{what}-{how}-{size}", [
                    (f"r5cut /myfs/f{number} {attribute} {how} {size}", False),
                    ("sync", False), *checks, ("quit", False)])
            said = [line.removeprefix("r5cut: ")
                for line in output.splitlines() if line.startswith("r5cut: ")]
            if checks and not problems:
                problems = host.checkfs_damage(output, 1)
                said += problems
            if problems or said:
                if not said:
                    print(output.rstrip())
                result.fail(f"{label}: " + "; ".join(said or problems[:4]),
                    "after a file got shorter, wait for its old pages without "
                    "a lock that writing a page needs, and let nobody make it "
                    "longer before that (docs/KERNEL.md, \"Writes that "
                    "fail\"); the logs are in "
                    f"generated/quality/cut-{name}/run")
            else:
                result.passed.append(label)
        if name != "ext2":
            # (ext2_sync.py does this on every kind of volume)
            label = f"{name}: two threads append"
            print(f"== {label}")
            problems, output = host.fssh_session(binary, work, env, "append", [
                *((f"r5append /myfs/append{i}", False) for i in range(5)),
                ("sync", False), *checks, ("quit", False)])
            if checks:
                problems += host.checkfs_damage(output, 1)
            problems += re.findall(r"^r5cut: (.*)", output, re.MULTILINE)
            if problems:
                print(output.rstrip())
                result.fail(f"{label}: " + "; ".join(problems[:4]),
                    "choose the place of an O_APPEND write with the lock held "
                    "that keeps the size of the file")
            else:
                result.passed.append(label)
        if name == "ext2":
            ext2_sync.run(host, binary, work, env, result)
        elif name == "ntfs":
            ntfs_links.run(host, binary, work, env, result)
