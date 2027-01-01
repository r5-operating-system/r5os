#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Build R5 code on a Linux host with AddressSanitizer and UBSan, and run it.

Four groups (scripts/quality/README.md):

  bfs          bfs_shell from haiku/src/tools/bfs_shell with the R5 copies of
               BFS and fs_shell from distro/kernel laid over the Haiku files,
               as scripts/apply-kernel-bugs.py does. The test makes a volume,
               writes, indexes, queries, mounts it again, reads everything
               back, deletes and runs checkfs; every command's status is
               checked. Then the same volume on a disk that refuses writes
               to the log, the superblock or a metadata block
               (bfs-write-faults.cpp), and writes that stop early
               (bfs-short-writes.cpp).
  ext2         The same for ext2: renames and removals on ext2, ext3 and ext4
               volumes, which e2fsck then checks (ext2_volume.py). Skipped
               without haiku/src/add-ons/kernel/file_systems/ext2 or
               e2fsprogs.
  installcore  distro/installcore, shared with R5 Setup for Windows: every
               source compiles, and a test in distro/installcore/tests runs.
               Skipped when the folder is not in the tree.
  scripts      the existing host tests in scripts/ (HOST_TESTS below).

The warnings that point at real bugs are errors (BUG_WARNINGS). R5 code also
gets -Wall -Wextra as plain warnings. Haiku code only gets the error list, so
its old warnings do not hide the new ones.

A compile_commands.json is written to the build folder; static-check.py hands
it to clang-tidy.

With --apps the current folder is a checkout of r5-apps. Only its own host
tests run then: the list in its host-tests.json, where each test has "source",
"includes" and, when it has more than one source, "others" (patterns). An
include folder that starts with "r5os:" is a folder of this repository.

Exit status: 0 when everything built and passed, 1 otherwise. The last lines
say what failed and what to do.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import functools
import itertools
import json
import multiprocessing
import multiprocessing.connection
import os
import pathlib
import pickle
import re
import resource
import select
import shutil
import signal
import struct
import subprocess
import sys
import traceback

import bfs_damaged_index
import bfs_sizes
import bfs_index
import bfs_log
import ext2_volume
import attribute_memory
import removed_pages
from shell_pipe import shell_pipe

R5OS = pathlib.Path(__file__).resolve().parents[2]
ROOT = R5OS
QUALITY = ROOT / "scripts" / "quality"

# Warnings that point at a real bug, not at style. -Werror=<name> also turns
# the warning on.
BUG_WARNINGS = [
    "address",
    "array-bounds",
    "dangling-pointer",
    "div-by-zero",
    "format-overflow",
    "format-security",
    "free-nonheap-object",
    "init-self",
    "memset-transposed-args",
    "mismatched-new-delete",
    "nonnull",
    "restrict",
    "return-type",
    "sequence-point",
    "shift-count-negative",
    "shift-count-overflow",
    "shift-negative-value",
    "sizeof-pointer-div",
    "sizeof-pointer-memaccess",
    "stringop-overflow",
    "uninitialized",
    "use-after-free",
]
BUG_WARNINGS_C = ["implicit-function-declaration", "incompatible-pointer-types"]
# Only for R5 code: old Haiku code casts an fd to a pointer to print it.
BUG_WARNINGS_R5 = ["int-to-pointer-cast"]

SANITIZE = [
    "-O1", "-g", "-fno-omit-frame-pointer",
    "-fsanitize=address,undefined",
]

# Each host test: source, include folders, the arguments to run it with,
# patterns of other source files that belong to it, and compiler flags for all
# of them. They run from the repository root, because some read files of the
# tree.
HOST_TESTS = [
    ("distro/apps/sendan/tests/html_to_text_test.cpp", [
        "distro/apps/sendan/tests/host", "distro/apps/sendan"]),
    ("scripts/amd-sfh-host/amd_sfh_test.cpp", [
        "scripts/amd-sfh-host/include",
        "distro/kernel/headers/private/drivers",
        "distro/kernel/src/add-ons/kernel/drivers/sensor/amd_sfh"]),
    ("scripts/check-copy-bands.cpp", ["distro/app_server"]),
    ("scripts/check-pm4-emit.cpp", [
        "scripts",
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/src/add-ons/accelerants/radeon_hd",
        "distro/graphics/src/add-ons/accelerants/radeon_hd/common",
        "distro/graphics/src/bin/r5-gpu-isolation",
        "distro/graphics/src/bin/r5-gpu-selftest"]),
    ("scripts/test-airplay-connections.cpp", ["distro/airplay"]),
    ("scripts/test-cast-message.cpp", ["distro/cast"]),
    ("scripts/test-cast-file-server.cpp", ["distro/cast"]),
    ("scripts/test-compose-period.cpp", []),
    ("scripts/test-network-share-rules.cpp", []),
    ("scripts/test-dhcp-timing.cpp", ["distro/rest/src/servers/net"]),
    ("scripts/test-disk-errors.cpp", [
        ".",
        "scripts/disk-host",
        "distro/kernel/src/add-ons/kernel/generic/scsi_periph",
        "haiku/src/add-ons/kernel/busses/scsi/ahci",
        "haiku/src/add-ons/kernel/bus_managers/ata",
        "haiku/headers/os/drivers",
        "haiku/headers/private/drivers"]),
    ("scripts/test-dying-stack.cpp", []),
    ("scripts/test-mdns-rules.cpp", ["distro/zeroconf"]),
    ("scripts/test-midi2-input.cpp", [
        "scripts/midi2-host",
        "distro/media/headers/os/midi2",
        "distro/media/src/kits/midi2"]),
    ("scripts/test-rdnss-list.cpp", ["distro/network"]),
    ("scripts/test-fault-signal.cpp", []),
    ("scripts/test-first-boot-file.cpp", ["distro/rest/src/servers/package"]),
    ("scripts/test-fw-stem.cpp", [
        "distro/graphics/src/add-ons/accelerants/radeon_hd/common"]),
    ("scripts/test-hdr-colors.cpp", [
        "distro/media/src/add-ons/media/plugins/ffmpeg"]),
    ("scripts/test-imap-copyuid.cpp", [
        "scripts/bt-host",
        "distro/mail/src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib",
        ]),
    ("scripts/test-imap-deleted.cpp", [
        "scripts/imap-host",
        "distro/mail/src/add-ons/mail_daemon/inbound_protocols/imap",
        "distro/mail/src/add-ons/mail_daemon/inbound_protocols/imap/imap_lib",
        ]),
    ("scripts/test-imap-stored-uids.cpp", [
        "scripts/bt-host",
        "distro/mail/src/add-ons/mail_daemon/inbound_protocols/imap"]),
    ("scripts/test-input-devices.cpp", ["distro/rest/src/servers/input"]),
    ("scripts/test-intel-gart.cpp", [
        "scripts/intel-host",
        "distro/graphics/headers/private/graphics/intel_extreme",
        "haiku/headers/private/graphics/intel_extreme",
        "haiku/headers/private/graphics/common",
        "haiku/headers/private/graphics",
        "haiku/headers/private/shared",
        "haiku/headers/os/add-ons/graphics",
        "haiku/headers/os/interface",
        "haiku/headers/os/drivers"]),
    ("scripts/test-intel-icelake-pll.cpp", [
        "scripts/intel-host",
        "distro/graphics/headers/private/graphics/intel_extreme",
        "haiku/headers/private/graphics/intel_extreme",
        "haiku/headers/private/graphics/common",
        "haiku/headers/private/graphics",
        "haiku/headers/private/shared",
        "haiku/headers/os/add-ons/graphics",
        "haiku/headers/os/interface",
        "haiku/headers/os/drivers"]),
    ("scripts/test-intel-share.cpp", [
        "scripts/intel-host",
        "distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme",
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/headers/private/graphics/intel_extreme",
        "haiku/headers/private/graphics/intel_extreme",
        "haiku/headers/private/graphics/common",
        "haiku/headers/private/graphics/vesa",
        "haiku/headers/private/graphics",
        "haiku/headers/os/add-ons/graphics",
        "haiku/headers/os/interface",
        "haiku/headers/os/drivers",
        "haiku/headers/private/kernel"]),
    ("scripts/test-fat-vcache.cpp", [
        "scripts/fat-host",
        "distro/kernel/src/add-ons/kernel/file_systems/fat"]),
    ("scripts/test-launch-job.cpp", [
        "scripts/launch-job-host",
        "haiku/src/servers/launch"]),
    ("scripts/test-launch-log.cpp", [
        "scripts/launch-host",
        "distro/rest/src/servers/launch"]),
    ("scripts/test-image-runs.cpp", ["scripts/image-runs-host", "distro/ui"]),
    ("scripts/test-memcpy-x86_64.cpp", [
        "distro/kernel/headers/private/system"]),
    ("scripts/test-mkdos.cpp", [
        "scripts/mkdos-host",
        "distro/kernel/src/add-ons/kernel/file_systems/fat",
        "haiku/src/add-ons/kernel/file_systems/fat"]),
    ("scripts/test-memory-rows.cpp", [
        "scripts/bt-host",
        "distro/app_server/skia"]),
    ("scripts/test-r5-gpu.cpp", [
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/src/add-ons/accelerants/radeon_hd/common"]),
    ("scripts/test-r5-gpu-checks.cpp", [
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/src/add-ons/accelerants/radeon_hd/common"]),
    ("scripts/test-r5-hang.cpp", [
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/src/add-ons/accelerants/radeon_hd/common"]),
    ("scripts/test-pop3-deleted.cpp", [
        "distro/mail/src/add-ons/mail_daemon/inbound_protocols/pop3"]),
    ("scripts/test-ntfs-shrink.cpp", [
        "scripts/ntfs-shrink-host",
        "distro/rest/src/apps/installer",
        "distro/kernel/headers/private/system"]),
    ("scripts/test-page-write-retry.cpp", [
        "distro/kernel/headers/private/kernel/vm",
        "distro/kernel/src/system/kernel/vm"]),
    ("scripts/test-r5-pixels.cpp", []),
    ("scripts/test-gpu-maker.cpp", [
        "scripts/start-host",
        "distro/graphics/headers/private/r5gpu"]),
    ("scripts/test-intel-one-driver.cpp", [
        "scripts/intel-host",
        "distro/graphics/gpu-shell",
        "distro/graphics/linux-layer/i915",
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/headers/private/graphics/intel_extreme",
        "haiku/headers/os/drivers",
        "haiku/headers/private/kernel"]),
    ("scripts/test-gpu-second-card.cpp", [
        "scripts/intel-host",
        "distro/graphics/gpu-shell",
        "distro/graphics/headers/private/r5gpu",
        "haiku/headers/os/drivers",
        "haiku/headers/private/kernel"]),
    ("scripts/test-gpu-start-check.cpp", [
        "scripts/start-host",
        "distro/graphics/headers/private/r5gpu"]),
    ("scripts/test-r5-mode-list.cpp", [
        "scripts/start-host",
        "distro/display/lib"]),
    ("scripts/test-r5-screens.cpp", [
        "scripts/screens-host",
        "distro/display/lib",
        "distro/graphics/headers/private/graphics"]),
    ("scripts/test-start-picture.cpp", ["distro/apps/vulkanteapot"]),
    ("scripts/test-r5-late-picture.cpp", ["distro/mesa/wsi"]),
    ("scripts/test-r5-share.cpp", ["distro/graphics/headers/private/r5gpu"]),
    ("scripts/test-r5-scale.cpp", [
        "scripts/r5-scale-host",
        "distro/desktop/headers/private/interface",
        "distro/desktop/src/servers/app",
        "distro/rest/src/servers/input"]),
    ("scripts/test-r5-thin-lines.cpp", [
        "scripts/r5-scale-host",
        "distro/desktop/src/servers/app"]),
    ("scripts/test-r5-rings.cpp", [
        "scripts/gpu-host",
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu"]),
    ("scripts/test-r5-shell.cpp", [
        "scripts/gpu-host",
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu",
        "distro/graphics/gpu-shell"]),
    ("scripts/test-r5-sched.cpp", ["distro/graphics/headers/private/r5gpu"]),
    ("scripts/test-r5-vm-pool.cpp", [
        "distro/graphics/headers/private/r5gpu",
        "distro/graphics/src/add-ons/accelerants/radeon_hd/common"]),
    ("scripts/test-tls-blocks.cpp", [
        "scripts/tls-host",
        "distro/rest/headers/private/system"]),
    ("scripts/test-tls-slot-table.cpp", []),
    ("scripts/test-tls-static-space.cpp", []),
    ("scripts/test-touch-gestures.cpp", [
        "scripts/touch-host",
        "distro/rest/headers/private/input",
        "distro/rest/src/add-ons/input_server/filters/touch",
        "distro/rest/src/servers/input"]),
    ("scripts/test-touch-hid.cpp", [
        "scripts/touch-host",
        "distro/rest/src/add-ons/kernel/drivers/input/hid_shared",
        "distro/kernel/src/add-ons/kernel/drivers/input/hid_shared",
        "haiku/src/add-ons/kernel/drivers/input/hid_shared",
        "distro/rest/headers/private/input",
        "haiku/headers/os/drivers",
        "haiku/headers/private/drivers"]),
    ("scripts/test-touchpad-pinch.cpp", [
        "scripts/touch-host",
        "distro/rest/src/add-ons/input_server/devices/mouse",
        "distro/rest/headers/private/input",
        "haiku/headers/private/input"]),
    ("scripts/test-tpoff-offset.cpp", ["."]),
    ("scripts/test-usb-audio-packets.cpp", [
        "distro/media/src/add-ons/kernel/drivers/audio/usb"]),
    ("scripts/test-usb-audio-range.cpp", [
        "distro/media/src/add-ons/kernel/drivers/audio/usb"]),
    ("scripts/test-usb-midi-sysex.cpp", [
        "scripts/midi2-host",
        "distro/media/headers/os/midi2",
        "distro/media/src/add-ons/kernel/drivers/midi/usb_midi"]),
    ("scripts/test-wired-range.cpp", []),
    ("scripts/test_ipv6_dad.cpp", ["distro/network"]),
    ("scripts/test-bt-link-key.cpp", [
        "scripts/bt-host",
        "distro/bluetooth/server"]),
    ("scripts/bt-rtkfw-test.cpp", [
        "scripts/bt-host",
        "distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic"],
        ["distro/firmware/realtek"]),
    ("scripts/test-smb-signing.c", [
        "distro/smb/src/libs/libsmb2",
        "distro/smb/headers/libs/libsmb2",
        "distro/smb/headers/libs/libsmb2/smb2"], [],
        # (not ntlmssp.c, the test has its own)
        ["distro/smb/src/libs/libsmb2/[!n]*.c"],
        ["-D_GNU_SOURCE", "-DHAVE_CONFIG_H",
            "-include", "scripts/smb-host/config.h"]),
]

# Host tests in scripts/ that are left out, and why. Printed on every run so
# the list does not get lost.
NOT_RUN = [
    ("scripts/test-gfx9-compute-ib.cpp", "reads a syslog from a 5625U boot in "
        "generated/, which is not in the repository"),
    ("scripts/test-ac-drm.c, test-r5-libdrm.c, test-r5-i915.c, "
        "test-r5-fence-page.c", "need the Mesa and libdrm sources of the "
        "WSL build (drm.h, amdgpu.h)"),
    ("scripts/test-r5-video-test.cpp", "run by test-r5-video-test.sh, which "
        "needs the Vulkan headers of the WSL build"),
    ("scripts/test-media-encoder.cpp, test-media-file.cpp, "
        "test-media-video.cpp, test-r5-films.cpp",
        "run by test-media-encoder.sh, which needs an "
        "FFmpeg for the host"),
    ("scripts/test-vulkan-view.cpp", "run by test-vulkan-view.sh, which "
        "needs Lavapipe on the host and the Vulkan headers of the WSL build"),
    ("scripts/test-r5-string-p1.c", "run by run-test-string-p1.sh with "
        "-march=x86-64-v2 and renamed symbols; not wired up yet"),
]

# BFS: what bfs_shell is built from (haiku/src/tools/bfs_shell/Jamfile,
# haiku/src/tools/fs_shell/Jamfile, haiku/src/build/libroot/Jamfile).
BFS_STAGE = [
    "headers",
    "src/tools/fs_shell",
    "src/tools/bfs_shell",
    "src/add-ons/kernel/file_systems/bfs",
    "src/add-ons/kernel/file_systems/shared",
    "src/system/kernel/fs/rootfs.cpp",
    "src/system/kernel/cache/block_cache.cpp",
    "src/system/kernel/cache/file_map.cpp",
    "src/build/libroot",
]
FS_SHELL_SOURCES = """atomic block_cache command_cp convertutf
    disk_device_manager driver_settings errno fcntl fd file_cache KPath hash
    kernel_export list lock module node_monitor partition_support path_util
    sem stat stat_util stdio string thread time uio unistd vfs
    external_commands_unix fssh""".split()
BFS_SOURCES = """bfs_disk_system BlockAllocator BPlusTree Attribute
    CheckVisitor Debug FileSystemVisitor Index Inode Journal Query
    ResizeVisitor Volume kernel_interface""".split()
LIBROOT_BUILD_SOURCES = "atomic errors fs fs_attr fs_descriptors misc sem " \
    "thread".split()
HOST_DEFINES = [
    "ARCH_x86_64", "_NO_INLINE_ASM", "__NO_INLINE__", "_GNU_SOURCE",
    "_FILE_OFFSET_BITS=64", "__STDC_FORMAT_MACROS", "__STDC_LIMIT_MACROS",
    "HAIKU_HOST_PLATFORM_LINUX", "HAIKU_HOST_PLATFORM_64_BIT",
    "HAIKU_HOST_USE_XATTR",
]

# What the BFS test does inside bfs_shell, in its non-interactive mode (-n):
# each command's status comes back on its own, so a failed command fails the
# test. The second session mounts the volume again, so what it reads back
# was written to the disk image, not only kept in the cache.
# (command, the command must fail)
TREE_FILES = 80
BFS_SESSIONS = [
    ("write, index, query, checkfs", [
        ("mkdir /myfs/a", False),
        ("cp :big.bin /myfs/a/big.bin", False),
        ("cp :small.txt /myfs/a/small.txt", False),
        ("cp -r :tree /myfs/tree", False),
        ("mkindex -t string r5_test_index", False),
        ("query name==small.txt", False),
        ("query name==file*.txt", False),
        ("checkfs", False),
        ("quit", False),
    ]),
    ("mount again, read back, delete, checkfs", [
        # The index was kept: making it again fails.
        ("mkindex -t string r5_test_index", True),
        ("cp /myfs/a/small.txt :small.back", False),
        ("cp -r /myfs/tree :tree.back", False),
        ("checkfs", False),
        ("rm -r /myfs/tree", False),
        ("rm /myfs/a/small.txt", False),
        ("mv /myfs/a/big.bin /myfs/a/moved.bin", False),
        ("cp /myfs/a/moved.bin :back.bin", False),
        ("sync", False),
        ("checkfs", False),
        ("quit", False),
    ]),
]
# A bfs_shell command or step that takes longer than this has hung.
BFS_TIMEOUT = 300


class Result:
    def __init__(self):
        self.failures: list[str] = []
        self.passed: list[str] = []
        self.commands: list[dict] = []

    def fail(self, what: str, hint: str) -> None:
        self.failures.append(f"{what}\n    -> {hint}")


def github() -> bool:
    return os.environ.get("GITHUB_ACTIONS") == "true"


def escape_data(text: str) -> str:
    """A GitHub workflow command's message."""
    return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def escape_property(text: str) -> str:
    """A GitHub workflow command's property value, such as file=."""
    return escape_data(text).replace(":", "%3A").replace(",", "%2C")


def annotate(level: str, path: str, line: int, message: str) -> None:
    if github():
        print(f"::{level} file={escape_property(path)},line={line}::"
            f"{escape_data(message)}")


def compiler_errors_to_annotations(output: str, path_map) -> None:
    """Turn "file:line:col: error: text" lines into GitHub annotations."""
    for match in re.finditer(r"^(\S+?):(\d+):\d+: error: (.*)$", output,
            re.MULTILINE):
        path = path_map(match.group(1))
        annotate("error", path, int(match.group(2)), match.group(3))


def run_compile(command: list[str], cwd: pathlib.Path) -> tuple[int, str]:
    try:
        process = subprocess.run(command, cwd=cwd, capture_output=True,
            text=True, timeout=600)
    except subprocess.TimeoutExpired:
        return 1, f"error: {command[0]} timed out after 600 s"
    return process.returncode, process.stdout + process.stderr


def clean(path: pathlib.Path) -> None:
    """Remove what an earlier run built, so nothing stale is reused."""
    if path.is_dir():
        shutil.rmtree(path)
    elif path.exists():
        path.unlink()


def warning_flags(r5_code: bool, c: bool) -> list[str]:
    flags = [f"-Werror={w}" for w in BUG_WARNINGS]
    if c:
        flags += [f"-Werror={w}" for w in BUG_WARNINGS_C]
    if r5_code:
        flags = ["-Wall", "-Wextra"] + flags \
            + [f"-Werror={w}" for w in BUG_WARNINGS_R5]
    return flags


def sanitizer_env(build: pathlib.Path) -> dict:
    env = dict(os.environ)
    env["ASAN_OPTIONS"] = "detect_leaks=1:abort_on_error=0:" \
        "strict_string_checks=1:detect_stack_use_after_return=1"
    env["LSAN_OPTIONS"] = f"suppressions={QUALITY / 'lsan.supp'}:" \
        "print_suppressions=0"
    env["UBSAN_OPTIONS"] = f"suppressions={QUALITY / 'ubsan.supp'}:" \
        "print_stacktrace=1:halt_on_error=1"
    return env


def compile_all(jobs: list[tuple[list[str], pathlib.Path, str]], result: Result,
        path_map, workers: int) -> bool:
    """jobs: (command, cwd, label). Returns True when all compiled."""
    ok = True
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        futures = {pool.submit(run_compile, cmd, cwd): (cmd, cwd, label)
            for cmd, cwd, label in jobs}
        for future in concurrent.futures.as_completed(futures):
            cmd, cwd, label = futures[future]
            status, output = future.result()
            if output.strip():
                print(output.rstrip())
            if status != 0:
                ok = False
                compiler_errors_to_annotations(output, path_map)
                result.fail(f"compile {label}",
                    "fix the compiler error above (warnings in the "
                    "-Werror list are bugs, see scripts/quality/README.md)")
    for cmd, cwd, label in jobs:
        source = next((a for a in cmd if a.endswith((".c", ".cpp"))), None)
        if source is not None:
            result.commands.append({"directory": str(cwd),
                "arguments": cmd, "file": str((cwd / source).resolve())})
    return ok


# #pragma mark - bfs


def stage_bfs(tree: pathlib.Path) -> dict[str, str]:
    """Copy the Haiku files bfs_shell needs, then the R5 copies over them.
    Returns staged path -> repository path, for messages."""
    origin: dict[str, str] = {}
    if tree.exists():
        shutil.rmtree(tree)
    haiku = ROOT / "haiku"
    for part in BFS_STAGE:
        source = haiku / part
        if not source.exists():
            raise SystemExit(f"error: {source} is missing; check out haiku/{part}"
                " (scripts/quality/README.md lists what the test reads)")
        target = tree / part
        if source.is_dir():
            shutil.copytree(source, target, symlinks=True)
            for file in source.rglob("*"):
                if file.is_file():
                    origin[str(tree / file.relative_to(haiku))] = \
                        str(file.relative_to(ROOT))
        else:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
            origin[str(target)] = str(source.relative_to(ROOT))
    # R5's copies, as scripts/apply-kernel-bugs.py installs them.
    overlay = ROOT / "distro" / "kernel"
    for file in sorted(overlay.rglob("*")):
        if not file.is_file():
            continue
        relative = file.relative_to(overlay)
        if not any(str(relative).startswith(p + "/") or str(relative) == p
                for p in BFS_STAGE):
            continue
        target = tree / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(file, target)
        origin[str(target)] = str(file.relative_to(ROOT))
    return origin


KERNEL_BLOCK_CACHE = "src/system/kernel/cache/block_cache.cpp"
# The other headers that it includes are made empty, see kernel_block_cache.h.
KERNEL_BLOCK_CACHE_KEEPS = ("unistd.h", "stdlib.h", "string.h", "errno.h",
    "sys/uio.h", "StackOrHeapArray.h")


def build_bfs(build: pathlib.Path, cc: str, cxx: str, workers: int,
        result: Result) -> pathlib.Path | None:
    tree = build / "bfs" / "tree"
    objects = build / "bfs" / "obj"
    origin = stage_bfs(tree)
    clean(objects)
    clean(build / "bfs" / "bfs_shell")
    objects.mkdir(parents=True)
    h = tree / "headers"

    def path_map(path: str) -> str:
        resolved = str(pathlib.Path(path).resolve()) if not path.startswith("/") \
            else path
        return origin.get(resolved, path)

    defines = [f"-D{d}" for d in HOST_DEFINES]
    fs_includes = [f"-I{p}" for p in (h / "build", h / "build/os",
        h / "build/os/kernel", h / "build/os/storage", h / "build/os/support",
        h / "private/fs_shell", h / "private/shared",
        h / "private/file_systems", tree / "src/tools/fs_shell")]
    bfs_includes = [f"-I{p}" for p in (h / "build", h / "build/os",
        h / "build/os/support", h / "private/shared", h / "private/storage",
        h / "private/fs_shell", h / "private", tree / "src/tools/fs_shell",
        tree / "src/add-ons/kernel/file_systems/bfs",
        tree / "src/add-ons/kernel/file_systems/shared")]
    libroot_includes = [f"-I{h / p}" for p in ("build", "build/os",
        "build/os/app", "build/os/drivers", "build/os/kernel",
        "build/os/interface", "build/os/storage", "build/os/support",
        "build/private/kernel", "build/private/libroot",
        "build/private/system", "private/system", "build/host/linux")]
    fs_defines = ["-DFS_SHELL=1", "-DHAIKU_BUILD_COMPATIBILITY_H",
        "-D__STRICT_ANSI__"]
    base = [cxx, "-c", *SANITIZE, "-Wno-multichar"]

    def flags_for(source: pathlib.Path) -> list[str]:
        # R5's own lines are inside Haiku files; the error list covers them.
        return warning_flags(False, False)

    jobs = []
    for name in FS_SHELL_SOURCES:
        source = tree / "src/tools/fs_shell" / f"{name}.cpp"
        # A failed write must not stop the shell: the test makes some fail.
        extra = ["-DFATAL(x)=fssh_dprintf x"] if name == "block_cache" else []
        jobs.append((base + ["-std=gnu++11", *fs_defines, *defines, *extra,
            *flags_for(source), *fs_includes, str(source),
            "-o", str(objects / f"fs_{name}.o")], tree, path_map(str(source))))
    for source in (tree / "src/system/kernel/fs/rootfs.cpp",
            tree / "src/system/kernel/cache/file_map.cpp"):
        jobs.append((base + ["-std=gnu++11", *fs_defines, *defines,
            *flags_for(source), *fs_includes, str(source),
            "-o", str(objects / f"fs_{source.stem}.o")], tree,
            path_map(str(source))))
    for name in ("bfs-write-faults", "bfs-short-writes", "bfs-no-memory",
            "bfs-stopped", "bfs-no-block", "bfs-held-contents", "bfs-disk-part"):
        source = QUALITY / f"{name}.cpp"
        jobs.append((base + ["-std=gnu++11", *fs_defines, *defines,
            *flags_for(source), *fs_includes, str(source),
            "-o", str(objects / f"{name}.o")], tree, str(source)))
    bfs_sources = [tree / "src/add-ons/kernel/file_systems/bfs" / f"{n}.cpp"
        for n in BFS_SOURCES]
    bfs_sources += [tree / "src/add-ons/kernel/file_systems/shared" / f"{n}.cpp"
        for n in ("DeviceOpener", "QueryParserUtils")]
    bfs_sources += [tree / "src/tools/bfs_shell" / f"{n}.cpp"
        for n in ("additional_commands", "command_checkfs",
            "command_resizefs")]
    bfs_sources += [QUALITY / "bfs-links.cpp", QUALITY / "bfs-log.cpp"]
    for source in bfs_sources:
        jobs.append((base + ["-std=c++11", "-fno-rtti", *fs_defines,
            *defines, *flags_for(source), *bfs_includes, str(source),
            "-o", str(objects / f"bfs_{source.stem}.o")], tree,
            path_map(str(source))))
    for name in LIBROOT_BUILD_SOURCES:
        source = tree / "src/build/libroot" / f"{name}.cpp"
        extra = ["-DBUILDING_HAIKU_ERROR_MAPPER=1"] if name == "errors" else []
        jobs.append((base + ["-std=gnu++11", *defines, *extra,
            "-include", str(h / "build/BeOSBuildCompatibility.h"),
            '-DHAIKU_BUILD_ATTRIBUTES_DIR="/tmp/r5-host-test-attributes"',
            "-D_HAIKU_BUILD_DONT_REMAP_FD_FUNCTIONS=1",
            *flags_for(source), *libroot_includes, str(source),
            "-o", str(objects / f"libroot_{name}.o")], tree,
            path_map(str(source))))

    # The block cache of the kernel, see kernel_block_cache.h.
    stubs = build / "bfs" / "kernel-headers"
    kernel_cache = tree / KERNEL_BLOCK_CACHE
    clean(stubs)
    for name in re.findall(r'^#include [<"](.*)[>"]', kernel_cache.read_text(),
            re.MULTILINE):
        if name not in KERNEL_BLOCK_CACHE_KEEPS:
            (stubs / name).parent.mkdir(parents=True, exist_ok=True)
            (stubs / name).write_text("")
    kernel_object = build / "bfs" / "kernel_block_cache.o"
    jobs.append((base + ["-std=gnu++14", *fs_defines, *defines,
        *flags_for(kernel_cache), f"-I{stubs}", *fs_includes,
        f"-I{h / 'private/shared'}",
        "-DFATAL(x)=fssh_dprintf x",
        "-include", str(QUALITY / "kernel_block_cache.h"), str(kernel_cache),
        "-o", str(kernel_object)], tree, path_map(str(kernel_cache))))

    print(f"== bfs: compiling {len(jobs)} files")
    if not compile_all(jobs, result, path_map, workers):
        return None
    binary = build / "bfs" / "bfs_shell"
    parts = sorted(str(o) for o in objects.glob("*.o"))
    own_cache = str(objects / "fs_block_cache.o")
    for target, linked in ((binary, parts),
            (kernel_cache_shell(binary), [str(kernel_object),
                *(part for part in parts if part != own_cache)])):
        status, output = run_compile([cxx, *SANITIZE, *linked,
            "-Wl,--wrap=fssh_write_pos,--wrap=fssh_writev_pos",
            "-Wl,--wrap=fssh_file_cache_write,--wrap=fssh_ioctl",
            "-Wl,--wrap=fssh_file_cache_create,--wrap=fssh_file_cache_delete",
            "-Wl,--wrap=fssh_file_cache_set_size,--wrap=fssh_file_cache_sync",
            "-Wl,--wrap=fssh_file_cache_read,--wrap=fssh_file_cache_write_back",
            "-Wl,--wrap=fssh_notify_stat_changed",
            "-Wl,--wrap=fssh_cache_start_transaction",
            "-Wl,--wrap=fssh_rw_lock_write_unlock",
            "-Wl,--wrap=fssh_recursive_lock_init,--wrap=fssh_recursive_lock_lock",
            "-Wl,--wrap=_ZN9BPlusTree6InsertER11TransactionPKhtl",
            "-Wl,--wrap=_ZN11Transaction5StartEP6Volumelb",
            "-Wl,--wrap=_ZN7Journal6UnlockEP11Transactionb",
            "-Wl,--wrap=_ZN5Inode13ReadAttributeEPKcilPhPm",
            "-Wl,--wrap=_ZNK5Inode7GetNameEPcm",
            "-Wl,--wrap=_ZN6Volume17UpdateLiveQueriesEP5InodePKciPKhmS5_m",
            "-Wl,--wrap=fssh_block_cache_get,--wrap=fssh_file_cache_read",
            "-Wl,--wrap=fssh_block_cache_get_etc",
            "-Wl,--wrap=fssh_geteuid,--wrap=malloc",
            "-Wl,--wrap=fssh_block_cache_get_writable",
            "-Wl,--wrap=fssh_block_cache_get_writable_etc",
            "-Wl,--wrap=fssh_block_cache_make_writable",
            "-Wl,--wrap=_ZN7FSShell17unrestricted_statEPKcP9fssh_stat",
            "-o", str(target), "-lpthread"], tree)
        if status != 0:
            print(output)
            result.fail(f"link {target.name}", "see the linker error above")
            return None
    return binary


def kernel_cache_shell(binary: pathlib.Path) -> pathlib.Path:
    """The bfs_shell that has the block cache of the kernel."""
    return binary.with_name("bfs_shell_kernel_cache")


SANITIZER_MARKERS = ("ERROR: AddressSanitizer", "ERROR: LeakSanitizer",
    "runtime error:")


def fssh_session(binary: pathlib.Path, work: pathlib.Path, env: dict,
        name: str, commands: list, image: str = "volume.img",
        statuses: dict | None = None,
        options: tuple = ()) -> tuple[list[str], str]:
    """Run commands in bfs_shell -n. bfs_shell reads a command from fd 3 and
    writes its status to fd 4 (haiku/src/tools/fs_shell/
    external_commands_unix.cpp). A command that may do either has None for
    "must fail"; a function in place of a command is called. statuses gets
    the status of every command. Returns (problems, output)."""
    log_path = work / (re.sub(r"\W+", "-", name) + ".log")
    command_read, command_write = shell_pipe()
    reply_read, reply_write = shell_pipe()
    problems: list[str] = []
    with open(log_path, "w") as log:
        process = subprocess.Popen(["bash", "-c",
            f'exec "$@" 3<&{command_read} 4>&{reply_write}', "bash",
            str(binary), "-n", *options, image], cwd=work, env=env,
            stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
            pass_fds=(command_read, reply_write))
        os.close(command_read)
        os.close(reply_write)
        replies = os.fdopen(reply_read, "rb", buffering=0)
        try:
            for command, must_fail in commands:
                if callable(command):
                    command()
                    continue
                os.write(command_write, command.encode() + b"\n")
                ready, _, _ = select.select([replies], [], [], BFS_TIMEOUT)
                if not ready:
                    problems.append(f"'{command}' timed out after "
                        f"{BFS_TIMEOUT} s")
                    break
                reply = b""
                while not reply.endswith(b"\n"):
                    ready, _, _ = select.select([replies], [], [], BFS_TIMEOUT)
                    byte = replies.read(1) if ready else b""
                    if not byte:
                        break
                    reply += byte
                if not reply.endswith(b"\n"):
                    problems.append(f"bfs_shell stopped during '{command}'")
                    break
                status = int(reply.strip() or b"0")
                if statuses is not None:
                    statuses[command] = status
                if must_fail and status == 0:
                    problems.append(f"'{command}' succeeded but must fail")
                elif must_fail is False and status != 0:
                    problems.append(f"'{command}' failed: {os.strerror(status)}"
                        if status > 0 else f"'{command}' failed: {status}")
        finally:
            os.close(command_write)
            replies.close()
            try:
                process.wait(timeout=BFS_TIMEOUT)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                problems.append(f"bfs_shell did not quit within {BFS_TIMEOUT} s")
    output = log_path.read_text(errors="replace")
    if process.returncode != 0:
        problems.append(f"exit status {process.returncode}")
    problems += [m.rstrip(":") for m in SANITIZER_MARKERS if m in output]
    return problems, output


def checkfs_damage(output: str, runs: int) -> list[str]:
    """What checkfs found wrong; it prints three counts per run."""
    checks = re.findall(r"(\d+) blocks (not allocated|already set|could be "
        r"freed)", output)
    damage = []
    if len(checks) < 3 * runs:
        damage.append(f"checkfs reported {len(checks)} of {3 * runs} counts")
    return damage + [f"checkfs: {n} blocks {what}" for n, what in checks
        if n != "0"]


READ_ONLY = "is read-only from now on"
SYNC_ERROR = "Error: syncing"
SYNC_FAILED = "couldn't sync"
# More folders than fit in the log of the test volume (2048 blocks)
FAULT_FOLDERS = 1000


def bfs_log_range(image: pathlib.Path) -> tuple[int, int]:
    """The first and the last byte of the log (disk_super_block in
    haiku/src/add-ons/kernel/file_systems/bfs/bfs.h)."""
    with open(image, "rb") as file:
        file.seek(512)
        block = file.read(512)
    block_size, block_shift = struct.unpack_from("<II", block, 40)
    ag_shift = struct.unpack_from("<i", block, 76)[0]
    group, start, length = struct.unpack_from("<iHH", block, 88)
    first = ((group << ag_shift) + start) << block_shift
    return first, first + length * block_size - 1


def bfs_inode_offset(image: pathlib.Path, name: str) -> int:
    """Where the inode with this name is. Only for a name used once. The log
    has copies of it: an inode says itself where it belongs (inode_num)."""
    data = image.read_bytes()
    ag_shift = struct.unpack_from("<i", data, 512 + 76)[0]
    found = []
    for offset in range(0, len(data), 2048):
        magic, group, start = struct.unpack_from("<IiH", data, offset)
        if magic == 0x3bbe0ad9 \
                and ((group << ag_shift) + start) * 2048 == offset \
                and name.encode() + b"\0" in data[offset:offset + 2048]:
            found.append(offset)
    if len(found) != 1:
        raise RuntimeError(f"{len(found)} inodes named {name}")
    return found[0]


def run_bfs_write_faults(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """BFS on a disk that refuses writes: the volume becomes read-only, sync
    reports it, and the next mount finds a volume without damage."""
    faults = work / "faults.txt"
    env["R5_WRITE_FAULTS"] = str(faults)
    log = bfs_log_range(work / "volume.img")
    hint = "the logs start with fault-"

    def arm(kind: str, first: int, last: int):
        return lambda: faults.write_text(f"{kind} {first} {last}\n")

    def session(name: str, commands: list, image: str,
            statuses: dict | None = None) -> tuple[list[str], str]:
        faults.unlink(missing_ok=True)
        problems, output = fssh_session(binary, work, env, "fault-" + name,
            commands, image, statuses)
        faults.unlink(missing_ok=True)
        return problems, output

    def finish(name: str, problems: list[str], *outputs: str) -> None:
        if problems:
            for output in outputs:
                lines = output.rstrip().splitlines()
                print("\n".join(lines[:60] + ["..."] + lines[-120:]
                    if len(lines) > 180 else lines))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]), hint)
        else:
            result.passed.append(f"bfs: {name}")

    # The log or the superblock refuses the next transaction.
    for name, kind, first, last in (
            ("write error in the log", "error", *log),
            ("short write in the log", "short", *log),
            ("write error in the superblock", "error", 512, 1023),
            ("the drive cannot write its cache", "flush-error", 0, 0),
            ("the drive does not answer anymore", "flush-timeout", 0, 0),
            # The next flush works, but the cache was lost.
            ("the drive was reset", "flush-reset", 0, 0),
            # (it did the flush before)
            ("the drive says that it cannot flush after it did",
                "flush-unknown", 0, 0)):
        print(f"== bfs: {name}")
        image = "fault.img"
        shutil.copy2(work / "volume.img", work / image)
        problems, output = session(name, [
            ("mkdir /myfs/before", False),
            ("sync", False),
            ("r5close /myfs/before/good", False),
            (arm(kind, first, last), None),
            ("mkdir /myfs/lost", False),
            ("r5close /myfs/before/bad", False),
            ("mkdir /myfs/refused", True),
            ("ls /myfs/before", False),
            ("r5fsync /myfs/before", True),
            ("sync", True),
            ("quit", False),
        ], image)
        # sync() and close() tell the program
        closes = re.findall(r"^.*r5close: (.*)$", output, re.MULTILINE)
        if closes != ["sync: ok, reader: ok, writer: ok",
                "sync: error, reader: ok, writer: error"]:
            problems.append(f"the errors of close: {closes}")
        if output.count(READ_ONLY) != 1:
            problems.append(f"{output.count(READ_ONLY)} read-only messages")
        if output.count(SYNC_FAILED) != 2:
            problems.append(f"{output.count(SYNC_FAILED)} of 2 syncs failed")
        again, output2 = session(name + ", mount again", [
            ("mkdir /myfs/before", True),
            ("mkdir /myfs/lost", False),
            ("mkdir /myfs/refused", False),
            ("checkfs", False),
            ("quit", False),
        ], image)
        finish(name, problems + again + checkfs_damage(output2, 1), output,
            output2)

    # Many drives have no such command, and that is no error.
    name = "the drive does not know how to flush its cache"
    print(f"== bfs: {name}")
    image = "fault.img"
    shutil.copy2(work / "volume.img", work / image)
    problems, output = session(name, [
        (arm("flush-unknown", 0, 0), None),
        ("mkdir /myfs/before", False),
        ("sync", False),
        ("mkdir /myfs/after", False),
        ("r5fsync /myfs/after", False),
        ("quit", False),
    ], image)
    for text in (READ_ONLY, SYNC_FAILED):
        if text in output:
            problems.append(f'"{text}" in the output')
    again, output2 = session(name + ", mount again", [
        ("mkdir /myfs/before", True),
        ("mkdir /myfs/after", True),
        ("checkfs", False),
        ("quit", False),
    ], image)
    finish(name, problems + again + checkfs_damage(output2, 1), output,
        output2)

    name = "the drive is busy for one flush"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, output = session(name, [
        ("mkdir /myfs/before", False), ("sync", False),
        (arm("flush-once", 0, 0), None),
        ("mkdir /myfs/after", False), ("r5fsync /myfs/after", False),
        ("sync", False), ("checkfs", False), ("quit", False),
    ], image)
    if READ_ONLY in output:
        problems.append("the volume is read-only")
    finish(name, problems + checkfs_damage(output, 1), output)

    # Everything is written, and the last flush of the unmount fails.
    name = "the drive cannot write its cache at the unmount"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, output = session(name, [
        ("mkdir /myfs/before", False), ("sync", False),
        (arm("flush-error", 0, 0), None), ("quit", False),
    ], image)
    if "Unmounting FS failed" not in output:
        problems.append("the unmount gave no error")
    else:
        # (bfs_shell stops with an error because of it)
        problems = [problem for problem in problems
            if "exit status 1" not in problem]
    finish(name, problems, output)

    # BFS finds damage while it reads. What was not in the log yet is lost, so
    # nothing may say that it is safe, and the disk stays as it is.
    name = "the volume is found to be damaged"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, output = session(name, [
        ("mkdir /myfs/before", False), ("sync", False),
        ("mkdir /myfs/lost", False), ("r5panic /myfs", False),
        (lambda: shutil.copy2(work / image, work / "stopped.img"), None),
        ("r5fsync /myfs/lost", True), ("r5fsync /myfs/before", True),
        ("sync", True), ("mkdir /myfs/refused", True), ("quit", False),
    ], image)
    if SYNC_FAILED not in output:
        problems.append("sync did not fail")
    if (work / image).read_bytes() != (work / "stopped.img").read_bytes():
        problems.append("something was written after that")
    again, output2 = session(name + ", mount again", [
        ("mkdir /myfs/before", True), ("mkdir /myfs/lost", False),
        ("checkfs", False), ("quit", False),
    ], image)
    finish(name, problems + again + checkfs_damage(output2, 1), output,
        output2)

    # The log refuses a change while it is made: with no sync in between, the
    # folder or file that fills the batch writes the log itself.
    for name, command, prepare in (
            ("a new folder fails", "mkdir /myfs/t/d{}", None),
            ("a new file fails", "touch /myfs/t/d{}", None),
            ("a larger size fails", "r5size /myfs/t/d{} 3000 all 0",
                "touch /myfs/t/d{}"),
            ("a write to a file fails", "r5write /myfs/t/d{} - n 0 3000 all 0",
                "touch /myfs/t/d{}"),
            ("removing a file fails", "rm /myfs/t/d{}", "touch /myfs/t/d{}")):
        print(f"== bfs: {name}")
        image = "fault.img"
        shutil.copy2(work / "volume.img", work / image)
        steps = [("mkdir /myfs/t", False)]
        if prepare is not None:
            steps += [(prepare.format(i), False) for i in range(FAULT_FOLDERS)]
        steps += [("sync", False), (arm("error", *log), None)]
        steps += [(command.format(i), None) for i in range(FAULT_FOLDERS)]
        statuses = {}
        problems, output = session(name, steps + [("ls /myfs/t", False),
            ("quit", False)], image, statuses)
        done = [i for i in range(FAULT_FOLDERS)
            if statuses.get(command.format(i)) == 0]
        if done != list(range(len(done))) or not 10 < len(done) < FAULT_FOLDERS:
            problems.append(f"{len(done)} changes made, or not in a row")
        if output.count(READ_ONLY) != 1:
            problems.append(f"{output.count(READ_ONLY)} read-only messages")
        # What could not be removed is still there.
        listed = {int(n) for n in re.findall(r"\bd(\d+)$",
            output.split(READ_ONLY)[-1], re.MULTILINE)}
        if command.startswith("rm ") \
                and listed != set(range(len(done), FAULT_FOLDERS)):
            problems.append(f"{len(listed)} files are left")
        first = statuses.get(command.format(len(done)))
        print(f"   {len(done)} changes made, the next one failed with {first}")
        more, output2 = session(name + ", mount again", [
            ("ls /myfs/t", False), ("checkfs", False), ("quit", False)], image)
        finish(name, problems + more + checkfs_damage(output2, 1), output,
            output2)

    # One bad metadata block: the volume works until the log is full.
    name = "write error in a metadata block"
    print(f"== bfs: {name}")
    image = "fault.img"
    shutil.copy2(work / "volume.img", work / image)
    problems, output = session(name + ", prepare", [
        ("mkdir /myfs/r5-bad-sector", False), ("mkdir /myfs/t", False),
        ("sync", False), ("quit", False)], image)
    bad = bfs_inode_offset(work / image, "r5-bad-sector")
    commands = [(arm("error", bad, bad + 2047), None),
        ("chmod 700 /myfs/r5-bad-sector", False)]
    for i in range(FAULT_FOLDERS):
        # (sync says that the bad block could not be written)
        commands += [(f"mkdir /myfs/t/d{i}", None), ("sync", None)]
    statuses: dict = {}
    more, output = session(name, commands + [("quit", False)], image, statuses)
    problems += more
    failed = output.count(SYNC_ERROR)
    print(f"   {failed} of {FAULT_FOLDERS} calls of sync() failed")
    if failed != FAULT_FOLDERS:
        problems.append(f"only {failed} calls of sync() failed")
    made = [i for i in range(FAULT_FOLDERS)
        if statuses.get(f"mkdir /myfs/t/d{i}") == 0]
    if made != list(range(len(made))) or not 10 < len(made) < FAULT_FOLDERS:
        problems.append(f"{len(made)} folders made, or not in a row")
    if output.count(READ_ONLY) != 1:
        problems.append(f"{output.count(READ_ONLY)} read-only messages")
    more, output2 = session(name + ", mount again", [
        ("ls /myfs/t", False), ("checkfs", False), ("quit", False)], image)
    problems += more + checkfs_damage(output2, 1)
    # Only the last folder may be gone: the log had no room for it.
    kept = {int(n) for n in re.findall(r"\bd(\d+)$", output2, re.MULTILINE)}
    if not set(made[:-1]) <= kept or not kept <= set(made):
        problems.append(f"{len(kept)} of {len(made)} folders are left")
    print(f"   read-only after {len(made)} folders, {len(kept)} are left")
    finish(name, problems, output, output2)

    # The block cache of the kernel writes blocks that lie next to each other at
    # once. The good ones around a bad one have to get to the disk (#5877).
    near = [f"r5-near-{i:02}" for i in range(40)]
    for name, whole in (("a bad block between good ones", False),
            ("no block can be written", True)):
        print(f"== bfs: {name}")
        shutil.copy2(work / "volume.img", work / image)
        problems, output = fssh_session(kernel_cache_shell(binary), work, env,
            "fault-" + name + ", prepare", [("mkdir /myfs/t", False)]
            + [(f"touch /myfs/t/{file}", False) for file in near]
            + [("sync", False), ("quit", False)], image)
        places = [bfs_inode_offset(work / image, file) for file in near]
        if places != list(range(places[0], places[0] + 40 * 2048, 2048)):
            problems.append("the inodes are not next to each other")
        bad = places[0] if whole else places[15]
        faults.unlink(missing_ok=True)
        more, output2 = fssh_session(kernel_cache_shell(binary), work, env,
            "fault-" + name,
            [(arm("error", bad, places[-1] if whole else bad + 2047), None)]
            + [(f"chmod 600 /myfs/t/{file}", False) for file in near]
            + [("sync", None), ("quit", None)], image)
        faults.unlink(missing_ok=True)
        data = (work / image).read_bytes()
        done = [place for place in places
            if struct.unpack_from("<I", data, place + 20)[0] & 0o777 == 0o600]
        tries = output2.count("could not write back")
        print(f"   {len(done)} of 40 written, {tries} writes failed")
        if len(done) != (0 if whole else 39):
            problems.append(f"{len(done)} of 40 blocks are on the disk")
        # A sync and an unmount write three times. One by one is 120 tries.
        if not (8 < tries <= 40 if whole else 0 < tries <= 8):
            problems.append(f"{tries} writes failed")
        more, output3 = session(name + ", mount again", [
            ("ls -l /myfs/t", False), ("checkfs", False), ("quit", False)],
            image)
        finish(name, problems + more + checkfs_damage(output3, 1), output,
            output2, output3)

    # The same with older entries in the log: they can be written, so the
    # volume works on until the log is full again.
    name = "write error in the newest entry of the log"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, output = session(name + ", prepare", [
        ("mkdir /myfs/r5-bad-sector", False), ("mkdir /myfs/t", False),
        ("sync", False), ("quit", False)], image)
    bad = bfs_inode_offset(work / image, "r5-bad-sector")
    older = len(made) * 3 // 4
    commands = [(arm("error", bad, bad + 2047), None)]
    for i in range(FAULT_FOLDERS):
        if i == older:
            commands += [("chmod 700 /myfs/r5-bad-sector", False)]
        # (sync says that the bad block could not be written)
        commands += [(f"mkdir /myfs/t/d{i}", None), ("sync", None)]
    statuses = {}
    more, output = session(name, commands + [("quit", False)], image, statuses)
    problems += more
    failed = output.count(SYNC_ERROR)
    print(f"   {failed} of {FAULT_FOLDERS} calls of sync() failed")
    if failed != FAULT_FOLDERS - older:
        problems.append(f"{failed} calls of sync() failed, not "
            f"{FAULT_FOLDERS - older}")
    count = sum(statuses.get(f"mkdir /myfs/t/d{i}") == 0
        for i in range(FAULT_FOLDERS))
    if not len(made) * 3 // 2 < count < FAULT_FOLDERS:
        problems.append(f"{count} folders made")
    print(f"   read-only after {count} folders, {older} of them before the "
        "bad block")
    more, output2 = session(name + ", mount again", [
        ("ls /myfs/t", False), ("checkfs", False), ("quit", False)], image)
    finish(name, problems + more + checkfs_damage(output2, 1), output, output2)

    # Making a volume on such a disk fails, and says so.
    name = "initialize with a write error in the log"
    print(f"== bfs: {name}")
    arm("error", *log)()
    init_env = dict(env)
    init_env["R5_WRITE_FAULTS"] = str(faults)
    with open(work / "fault.img", "wb") as file:
        file.truncate(64 * 1024 * 1024)
    try:
        process = subprocess.run([str(binary), "--initialize", "fault.img",
            "R5 test", "block_size 2048"], cwd=work, env=init_env,
            capture_output=True, text=True, timeout=BFS_TIMEOUT)
    except subprocess.TimeoutExpired:
        result.fail(f"bfs: {name}: timed out after {BFS_TIMEOUT} s", hint)
        return
    finally:
        faults.unlink(missing_ok=True)
    output = process.stdout + process.stderr
    problems = [m.rstrip(":") for m in SANITIZER_MARKERS if m in output]
    if process.returncode != 1:
        problems.append(f"exit status {process.returncode}, not 1")
    finish(name, problems, output)


def run_bfs_initialize_error(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """Making a volume fails when its metadata can't be written. The file size
    limit refuses every write behind the log, where the root folder goes."""
    name = "initialize with a write error behind the log"
    print(f"== bfs: {name}")
    limit = bfs_log_range(work / "volume.img")[1] + 1

    def refuse_writes() -> None:
        signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
        resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit))

    with open(work / "refused.img", "wb") as image:
        image.truncate(64 * 1024 * 1024)
    try:
        process = subprocess.run([str(binary), "--initialize", "refused.img",
            "R5 test", "block_size 2048"], cwd=work, env=env,
            capture_output=True, text=True, timeout=BFS_TIMEOUT,
            preexec_fn=refuse_writes)
    except subprocess.TimeoutExpired:
        result.fail(f"bfs: {name}: timed out after {BFS_TIMEOUT} s",
            "look for a hang in Volume::Initialize()")
        return
    output = process.stdout + process.stderr
    problems = [m.rstrip(":") for m in SANITIZER_MARKERS if m in output]
    if "could not write back block" not in output:
        problems.append("no write was refused")
    if process.returncode != 1:
        problems.append(f"exit status {process.returncode}, not 1")
    if problems:
        print(output.rstrip())
        result.fail(f"bfs: {name}: " + "; ".join(problems),
            "Volume::Initialize() has to report the error of Sync()")
    else:
        result.passed.append(f"bfs: {name}")


def run_bfs_initialize_small(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """Making a volume on a disk just larger than the log: there is room for
    an inode, but not for its B+tree (#5867)."""
    for size in (524, 528):
        name = f"initialize on a disk of {size} KB"
        print(f"== bfs: {name}")
        with open(work / "small.img", "wb") as image:
            image.truncate(size * 1024)
        try:
            process = subprocess.run([str(binary), "--initialize", "small.img",
                "R5 test", "block_size 1024"], cwd=work, env=env,
                capture_output=True, text=True, timeout=BFS_TIMEOUT)
        except subprocess.TimeoutExpired:
            result.fail(f"bfs: {name}: timed out after {BFS_TIMEOUT} s",
                "look for a hang in Volume::Initialize()")
            continue
        output = process.stdout + process.stderr
        problems = [m.rstrip(":") for m in SANITIZER_MARKERS if m in output]
        if "No space left on device" not in output:
            problems.append("it did not say that there is no space")
        if process.returncode != 1:
            problems.append(f"exit status {process.returncode}, not 1")
        if problems:
            print(output.rstrip())
            result.fail(f"bfs: {name}: " + "; ".join(problems),
                "look at ~InodeAllocator() in bfs/Inode.cpp")
        else:
            result.passed.append(f"bfs: {name}")


def run_bfs_attribute_pieces(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """An attribute that is written in pieces keeps what it had (#6318): in the
    inode, when it moves to a file of its own, and in that file. A small
    attribute behind it in the inode stays as it is, also when a piece is so far
    behind the start that there is no space for it."""
    name = "attributes written in pieces"
    print(f"== bfs: {name}")
    image = "pieces.img"
    shutil.copy2(work / "volume.img", work / image)
    # (name, the pieces as position and length). An inode has 2048 bytes.
    cases = [
        ("appended by 100", [(i * 100, 100) for i in range(30)]),
        ("appended by 5000", [(i * 5000, 5000) for i in range(6)]),
        ("in the middle, inode", [(0, 300), (100, 20)]),
        ("in the middle, file", [(0, 9000), (100, 20), (8000, 10)]),
        ("grows out of the inode", [(0, 1000), (900, 3000)]),
        ("gap in the inode", [(0, 50), (200, 50)]),
        ("gap to a file", [(0, 100), (13000, 100)]),
        ("first piece at 50", [(50, 100), (150, 100)]),
        ("first piece at 3000", [(3000, 100), (3100, 100)]),
        ("replaced by less", [(0, 300), (0, 20)]),
        ("replaced by less, from a file", [(0, 9000), (0, 20)]),
    ]
    commands = []
    again = []
    checks = []
    for index, (label, pieces) in enumerate(cases):
        path = f"/myfs/pieces{index}"
        want = b""
        for number, (pos, length) in enumerate(pieces):
            letter = chr(ord("a") + number % 26)
            commands.append((f"r5write {path} R5:data {letter} {pos} {length} "
                "all 0", False))
            piece = letter.encode() * length
            if pos == 0:
                # A write at the start replaces the attribute.
                want = piece
            else:
                want = want[:pos] + bytes(max(0, pos - len(want))) + piece \
                    + want[pos + length:]
            if number == 0:
                commands.append((f"r5write {path} R5:next N 0 40 all 0", False))
        for step, target in (("now", commands), ("again", again)):
            for attribute, contents in (("data", want), ("next", b"N" * 40)):
                back = f"pieces-{index}-{attribute}-{step}.bin"
                (work / back).unlink(missing_ok=True)
                target.append((f"r5read {path} R5:{attribute} {back}", False))
                checks.append((f"{label}, {attribute}, {step}", work / back,
                    contents))
    # Behind 4 GiB there is no space, and the inode is not the place for it:
    # the position must not lose its high bits.
    far = 1 << 32
    for index, before in enumerate((b"", b"o" * 100)):
        path = f"/myfs/far{index}"
        commands.append((f"r5write {path} R5:next N 0 40 all 0", False))
        if before:
            commands.append((f"r5write {path} R5:data o 0 {len(before)} all 0",
                False))
        for pos in (far, far + 50, (1 << 63) - 200):
            commands.append((f"r5write {path} R5:data x {pos} 10 all 0", True))
        for step, target in (("now", commands), ("again", again)):
            for attribute, contents in (("data", before), ("next", b"N" * 40)):
                if not contents:
                    continue
                back = f"pieces-far{index}-{attribute}-{step}.bin"
                (work / back).unlink(missing_ok=True)
                target.append((f"r5read {path} R5:{attribute} {back}", False))
                checks.append((f"behind 4 GiB, {attribute}, {step}",
                    work / back, contents))
    end = [("sync", False), ("checkfs", False), ("quit", False)]
    problems, output = fssh_session(binary, work, env, "pieces",
        commands + end, image)
    more, output2 = fssh_session(binary, work, env, "pieces-again",
        again + end, image)
    problems += more
    for label, path, want in checks:
        got = path.read_bytes() if path.is_file() else None
        if got is None:
            problems.append(f"{label}: cannot be read")
        elif got != want:
            wrong = next((i for i, (a, b) in enumerate(zip(got, want))
                if a != b), min(len(got), len(want)))
            problems.append(f"{label}: {len(got)} bytes of {len(want)}, wrong "
                f"from {wrong} on")
    problems += checkfs_damage(output + output2, 2)
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
            "look at Inode::WriteAttribute() and Inode::_AddSmallData() in "
            "bfs/Inode.cpp; the files and logs start with pieces")
    else:
        result.passed.append(f"bfs: {name}")


def run_bfs_attribute_search(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """A search finds a file by what an attribute has after a part of it was
    written, and not by what it had before (#6340)."""
    name = "searches after a part of an attribute was written"
    print(f"== bfs: {name}")
    image = "attribute-search.img"
    shutil.copy2(work / "volume.img", work / image)
    # (name, the pieces as letter, position and length, whether the inode is
    # full, what finds the file, what does not)
    cases = [
        ("in the middle", [("a", 0, 4), ("b", 2, 1)], False, "aaba", "aaaa"),
        ("longer", [("a", 0, 4), ("b", 4, 2)], False, "aaaabb", "aaaa"),
        ("over the end", [("a", 0, 4), ("b", 3, 3)], False, "aaabbb", "aaaa"),
        ("in a file", [("a", 0, 9000), ("b", 3, 1)], False, "aaaba*", "aaaa*"),
        ("moves to a file", [("a", 0, 1000), ("b", 3, 3000)], False, "aaabb*",
            "aaaa*"),
        ("behind the key", [("a", 0, 9000), ("b", 300, 1)], False, "aaaa*",
            "*b*"),
        ("replaced by less", [("a", 0, 9), ("b", 0, 3)], False, "bbb", "a*"),
        ("replaced by less, from a file", [("a", 0, 9000), ("b", 0, 3)], False,
            "bbb", "a*"),
        # It stays in its file, and so does what is behind the new part.
        ("the start of a file", [("a", 0, 40), ("b", 0, 30)], True,
            "b" * 30 + "a" * 10, "a*"),
    ]
    commands = [("mkindex -t string R5:searched", False)]
    questions = []
    for index, (label, pieces, full, finds, misses) in enumerate(cases):
        path = f"/myfs/searched{index}"
        if full:
            commands += [(f"r5write {path} R5:fill{size} f 0 {size} all 0",
                False) for size in (1700, 40, 30, 20, 10, 5, 2, 1)]
        commands += [(f"r5write {path} R5:searched {letter} {pos} {length} "
            "all 0", False) for letter, pos, length in pieces]
        questions += [(label, path, f"R5:searched=={finds}", True),
            (label, path, f"R5:searched=={misses}", False)]
    # Without an index the type counts, and a program that opened the attribute
    # does not name it.
    path = "/myfs/typed"
    commands += [(f"r5write {path} R5:typed a 0 4 all 0", False),
        (f"r5write {path} R5:typed b 2 1 all 0", False)]
    questions += [("the type stays", path,
        f'((name=="typed")&&(R5:typed=="{value}"))', found)
        for value, found in (("aaba", True), ("aaaa", False))]
    # A number that was made longer is in the index with its first bytes.
    path = "/myfs/number"
    commands += [("mkindex -t int32 R5:longer", False)]
    commands += [(f"r5write {path} R5:longer {letter} {pos} {length} all 0",
        False) for letter, pos, length in (("a", 0, 4), ("a", 4, 4),
            ("b", 1, 1))]
    questions += [("a longer number", path, f"R5:longer=={value}", found)
        for value, found in ((0x61616261, True), (0x61616161, False))]
    asks = []
    for number, (_, _, query, _) in enumerate(questions):
        asks += [(f"r5say case {number}.", False), (f"query {query}", False)]
    end = [("r5say case end.", False), ("checkfs", False), ("quit", False)]
    problems = []
    # From the live volume, and after mounting it again.
    for step, first in (("now", commands), ("again", [])):
        more, output = fssh_session(binary, work, env, f"searched-{step}",
            first + asks + end, image)
        problems += more + checkfs_damage(output, 1)
        for number, (label, path, query, found) in enumerate(questions):
            answer = output.partition(f"case {number}.\n")[2]
            answer = answer.partition("case ")[0]
            files = re.findall(r"^\s*(/myfs/\S+)\s*$", answer, re.M)
            if (path in files) != found:
                problems.append(f"{label}, {step}: {query} finds {files}")
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
            "look at the end of Inode::WriteAttribute() in bfs/Inode.cpp; the "
            "logs start with searched")
    else:
        result.passed.append(f"bfs: {name}")


def run_bfs_attribute_index_errors(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """The index of an attribute that has a file of its own (#6360): after an
    index that refused a new value, and after an old BFS that did not tell the
    index about it."""
    def finish(name: str, problems: list[str], where: str) -> None:
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]), where)
        else:
            result.passed.append(f"bfs: {name}")

    # These fill the inode, so that a short attribute gets a file, too.
    def fill(path: str) -> list:
        return [(f"r5write {path} R5:fill{size} f 0 {size} all 0", False)
            for size in (1700, 40, 30, 20, 10, 5, 2, 1)]

    name = "an index refuses the new value of an attribute"
    print(f"== bfs: {name}")
    image = "attribute-index.img"
    shutil.copy2(work / "volume.img", work / image)
    kept = work / "attribute-index.bin"
    problems: list[str] = []
    for pos, length in ((0, 4), (2, 2), (1, 1)):
        path = f"/myfs/refused{pos}"
        kept.unlink(missing_ok=True)
        commands = ([("mkindex -t int32 R5:number", False)] if pos == 0
            else []) + fill(path)
        more, output = fssh_session(binary, work, env, f"refused-{pos}",
            commands + [(f"r5write {path} R5:number a 0 4 all 0", False),
            ("sync", False), ("r5fail insert32 1", False),
            (f"r5write {path} R5:number b {pos} {length} all 0", True),
            ("r5fail left", False),
            (f"r5read {path} R5:number {kept.name}", False),
            ("checkfs", False), ("quit", False)], image)
        problems += more + checkfs_damage(output, 1)
        if not kept.exists() or kept.read_bytes() != b"a" * 4:
            problems.append(f"at {pos}: the attribute is "
                f"{kept.read_bytes() if kept.exists() else None}")
    finish(name, problems, "look at the end of Inode::WriteAttribute() in "
        "bfs/Inode.cpp; the logs start with refused")

    name = "checkfs replaces an old value in an index"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    paths = [f"/myfs/old{number}" for number in range(3)]
    problems, output = fssh_session(binary, work, env, "old-value-prepare",
        [("mkindex -t string R5:searched", False)]
        + [(f"r5write {path} R5:searched {letter} 0 9000 all 0", False)
            for path, letter in zip(paths, "qrs")]
        + [("sync", False), ("quit", False)], image)
    # The data of the first two changes on the disk, the index does not.
    data = (work / image).read_bytes()
    for old, new in ((b"q", b"y"), (b"r", b"z")):
        at = [at for at in range(0, len(data), 2048)
            if data[at:at + 2048] == old * 2048]
        if len(at) != 4:
            problems.append(f"{len(at)} full blocks with {old!r}, not 4")
            continue
        data = data[:at[0]] + new * 4 + data[at[0] + 4:]
    (work / image).write_bytes(data)
    # A check that may not repair changes nothing: the next one finds the same.
    statuses: dict = {}
    for log, command in (("look", "checkfs -c"), ("look-again", "checkfs -c"),
            ("repair", "checkfs")):
        more, output = fssh_session(binary, work, env, f"old-value-{log}",
            [(command, None), ("quit", False)], image, statuses)
        problems += more
        if "2 entries have an old value of the attribute" not in output:
            problems.append(f"{log}: the check does not name them")
        if "not repaired" in output:
            problems.append(f"{log}: the check speaks of a failed repair")
    asks = [("checkfs", False)]
    values = ("yyyyq", "qqqqq", "zzzzr", "rrrrr", "sssss")
    for value in values:
        asks += [(f"r5say case {value}.", False),
            (f"query R5:searched=={value}*", False)]
    more, output = fssh_session(binary, work, env, "old-value-after",
        asks + [("r5say case end.", False), ("quit", False)], image)
    problems += more + checkfs_damage(output, 1)
    if "old value" in output:
        problems.append("the second check still finds old values")
    for value, path in zip(values, (paths[0], None, paths[1], None, paths[2])):
        answer = output.partition(f"case {value}.\n")[2].partition("case ")[0]
        files = re.findall(r"^\s*(/myfs/\S+)\s*$", answer, re.M)
        if files != ([path] if path else []):
            problems.append(f"{value}* finds {files}")
    finish(name, problems, "look at CheckVisitor::_ReplaceChangedEntries(); the "
        "logs start with old-value")


def run_bfs_part_of_disk(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """bfs_shell on a part of a disk (--start-offset, --end-offset): the volume
    gets the size of that part, resizefs does not make it larger, and what is
    around the part stays as it was (#6234)."""
    name = "a part of a disk"
    print(f"== bfs: {name}")
    mebibyte = 1024 * 1024
    image = "disk-part.img"
    disk, start, end = 96 * mebibyte, 8 * mebibyte, 56 * mebibyte
    env = {**env, "R5_DISK_SIZE": str(disk)}
    (work / "part.bin").write_bytes(b"p" * 3 * mebibyte)
    problems: list[str] = []
    for label, options, last in (
            ("both limits", ("--start-offset", str(start), "--end-offset",
                str(end)), end),
            ("only the start", ("--start-offset", str(start)), disk),
            ("an end behind the disk", ("--start-offset", str(start),
                "--end-offset", str(2 * disk)), disk)):
        (work / image).write_bytes(b"d" * disk)
        process = subprocess.run([str(binary), "--initialize", *options, image,
            "Part", "block_size 2048"], cwd=work, env=env, capture_output=True,
            text=True, timeout=BFS_TIMEOUT)
        if process.returncode != 0:
            problems.append(f"{label}: initialize failed: "
                + (process.stdout + process.stderr)[-200:])
            continue
        log = "disk-part-" + label.replace(" ", "-")
        more, output = fssh_session(binary, work, env, log,
            [("cp :part.bin /myfs/part.bin", False), ("sync", False),
            (f"resizefs {last - start + mebibyte}", True),
            ("checkfs", False), ("quit", False)], image, options=options)
        problems += [f"{label}: {problem}" for problem in more
            + checkfs_damage(output, 1)]
        data = (work / image).read_bytes()
        if data[:start] != b"d" * start:
            problems.append(f"{label}: something changed before the part")
        if data[last:] != b"d" * (disk - last):
            problems.append(f"{label}: something changed behind the part")
        # num_blocks in the super block, which is 512 bytes into the volume
        blocks = int.from_bytes(data[start + 512 + 48:start + 512 + 56],
            "little")
        if blocks != (last - start) // 2048:
            problems.append(f"{label}: the volume has {blocks} blocks, not "
                f"{(last - start) // 2048}")
    (work / image).unlink(missing_ok=True)
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
            "look at partition_support.cpp and fssh_ioctl() in fs_shell; the "
            "logs start with disk-part")
    else:
        result.passed.append(f"bfs: {name}")


def run_bfs_short_writes(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """A write that stops early keeps what the file had, and nothing more: no
    byte of the file is lost, and what the blocks held before is not in it."""
    hint = "look at the end of Inode::WriteAt() in bfs/Inode.cpp; the files " \
        "and logs start with short-"
    image = "short.img"
    shutil.copy2(work / "volume.img", work / image)
    # The blocks the test gets are full of x.
    (work / "junk.bin").write_bytes(b"x" * 24 * 1024 * 1024)
    setup = [("cp :junk.bin /myfs/junk", False), ("sync", False),
        ("rm /myfs/junk", False), ("sync", False)]

    # (name, old size, position, length, how, bytes until it stops). The
    # block size is 2048 and a page has 4096 bytes.
    old = 100_000
    cases = [
        ("before the old end", old, 0, 200_000, "short", 10_000),
        ("before the old end, page", old, 4096, 200_000, "short", 8192),
        ("one byte before the old end", old, 0, 200_000, "short", old - 1),
        ("at the old end", old, 0, 200_000, "short", old),
        ("one byte after the old end", old, 0, 200_000, "short", old + 1),
        ("after the old end", old, 50_000, 200_000, "short", 90_000),
        ("nothing written", old, 50_000, 200_000, "short", 0),
        ("append", old, old, 200_000, "short", 70_000),
        ("append, nothing written", old, old, 200_000, "short", 0),
        ("behind the end", old, 150_000, 200_000, "short", 70_000),
        ("behind the end, nothing written", old, 150_000, 200_000, "short", 0),
        ("in the gap", old, 150_000, 200_000, "gap", 10_000),
        ("error before the old end", old, 0, 200_000, "error", 10_000),
        ("error after the old end", old, 0, 200_000, "error", 150_000),
        ("error at once", old, 50_000, 200_000, "error", 0),
        ("error in append", old, old, 200_000, "error", 10_000),
        ("error behind the end", old, 150_000, 200_000, "error", 10_000),
        ("new file", 0, 0, 200_000, "short", 10_000),
        ("new file, error", 0, 0, 200_000, "error", 10_000),
        ("no growth", old, 10_000, 50_000, "short", 10_000),
        ("large file", 9_000_000, 1_000_000, 10_000_000, "short", 3_000_000),
        ("complete", old, 50_000, 200_000, "all", 0),
        ("complete, behind the end", old, 150_000, 200_000, "all", 0),
    ]
    grown = 5000

    def expected(case) -> tuple[bytes, range]:
        """The contents, and the bytes that may be old or new: a write that
        failed says nothing about what it had written by then."""
        _, size, pos, length, how, stop = case
        data = b"o" * size
        if how == "all":
            stop = length
        if how in ("error", "gap"):
            last = min(size, pos + stop) if how == "error" else 0
            return data, range(pos, max(pos, last))
        if stop == 0:
            return data, range(0)
        new = data[:pos] + bytes(max(0, pos - size)) + b"n" * stop
        return new + data[len(new):], range(0)

    def compare(name: str, path: pathlib.Path, want: bytes, either: range,
            problems: list[str]) -> None:
        if not path.is_file():
            problems.append(f"{name}: cannot be read")
            return
        got = path.read_bytes()
        if len(got) != len(want):
            problems.append(f"{name}: {len(got)} bytes, not {len(want)}")
        wrong = [i for i in range(min(len(got), len(want)))
            if got[i] != want[i] and i not in either]
        if wrong:
            problems.append(f"{name}: {len(wrong)} wrong bytes from "
                f"{wrong[0]} on, {bytes([got[wrong[0]]])!r}")

    for kind in ("file", "attribute"):
        name = f"writes that stop early, {kind}"
        print(f"== bfs: {name}")
        commands = setup if kind == "file" else []
        checks = []
        returns = []
        again = []
        for index, case in enumerate(cases):
            label, size, pos, length, how, stop = case
            if kind == "attribute" and (size > old or size == 0):
                continue
            path = f"/myfs/{kind}{index}"
            attribute = "-" if kind == "file" else "R5:data"
            commands = commands + [
                (f"r5write {path} {attribute} o 0 {size} all 0", False),
                (f"r5write {path} {attribute} n {pos} {length} {how} "
                    f"{stop}", how in ("error", "gap"))]
            returns += [size, {"all": length, "short": stop}.get(how, -1)]
            want, either = expected(case)
            for step in ("now", "again"):
                back = f"short-{kind}{index}-{step}.bin"
                (work / back).unlink(missing_ok=True)
                read = (f"r5read {path} {attribute} {back}", False)
                (commands if step == "now" else again).append(read)
                checks.append((f"{label}, {step}", work / back, want, either))
            if kind == "file":
                # A file that grows after that shows zeros.
                back = f"short-{kind}{index}-grown.bin"
                (work / back).unlink(missing_ok=True)
                again += [(f"r5size {path} {len(want) + grown} all 0", False),
                    (f"r5read {path} - {back}", False)]
                checks.append((f"{label}, grown", work / back,
                    want + bytes(grown), either))
        if kind == "file":
            # Setting a larger size writes zeros too, and that can stop.
            commands += [("r5write /myfs/size - o 0 5000 all 0", False),
                ("r5size /myfs/size 300000 gap 20000", True)]
            returns.append(5000)
            for target, step in ((commands, "now"), (again, "again")):
                back = f"short-size-{step}.bin"
                (work / back).unlink(missing_ok=True)
                target.append((f"r5read /myfs/size - {back}", False))
                checks.append((f"set size, {step}", work / back, b"o" * 5000,
                    range(0)))
        commands += [("sync", False), ("checkfs", False), ("quit", False)]
        again += [("sync", False), ("checkfs", False), ("quit", False)]
        problems, output = fssh_session(binary, work, env, "short-" + kind,
            commands, image)
        more, output2 = fssh_session(binary, work, env,
            f"short-{kind}-again", again, image)
        problems += more
        got = [int(n) for n in re.findall(r"r5write returned (-?\d+)",
            output)]
        if [max(n, -1) for n in got] != returns:
            problems.append(f"the writes returned {got}, not {returns}")
        for label, path, want, either in checks:
            compare(label, path, want, either, problems)
        problems += checkfs_damage(output + output2, 2)
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]), hint)
        else:
            result.passed.append(f"bfs: {name}")
    (work / "junk.bin").unlink()


def run_bfs_cut_and_stopped(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """A file that is cut to nothing and written again gets the size of what
    was written, on a volume with a size index and on one without."""
    for kind in ("size index", "no size index"):
        name = f"cut and stopped early, {kind}"
        print(f"== bfs: {name}")
        image = "cut.img"
        shutil.copy2(work / "volume.img", work / image)
        problems = []
        if kind == "no size index":
            process = subprocess.run([str(binary), "--initialize", image,
                "R5 test", "noindex true; block_size 2048"], cwd=work, env=env,
                capture_output=True, text=True, timeout=BFS_TIMEOUT)
            if process.returncode != 0:
                problems.append(f"initialize: status {process.returncode}")
        # (file, how, bytes until it stops, contents). The old size is the size
        # that the write asks for: it is still the one in the index. The inode
        # only knows that size after a new mount.
        cases = [("short", 10_000, b"n" * 10_000), ("error", 10_000, b"")]
        before = []
        commands = []
        again = []
        checks = []
        for how, stop, want in cases:
            path = f"/myfs/{how}"
            before.append((f"r5write {path} - o 0 100000 all 0", False))
            commands.append((f"r5write {path} -cut n 0 100000 {how} {stop}",
                how == "error"))
            for target, step in ((commands, "now"), (again, "again")):
                back = work / f"cut-{how}-{step}.bin"
                back.unlink(missing_ok=True)
                target.append((f"r5read {path} - {back.name}", False))
                checks.append((f"{how}, {step}", back, want))
        end = [("sync", False), ("checkfs", False), ("quit", False)]
        if kind == "size index":
            # the index has the new size, and no longer the old one
            commands += [("r5saver /myfs", False),
                ("query size==10000", False),
                ("query size==100000", False)]
        problems += fssh_session(binary, work, env, name + " before",
            before + end, image)[0]
        more, output = fssh_session(binary, work, env, name, commands + end,
            image)
        more2, output2 = fssh_session(binary, work, env, name + " again",
            again + end, image)
        problems += more + more2
        for label, back, want in checks:
            got = back.read_bytes() if back.is_file() else b"?"
            if got != want:
                problems.append(f"{label}: {len(got)} bytes, not {len(want)}, "
                    "or other contents")
        if kind == "size index" and re.findall(r"^\s*/myfs/(\w+)\s*$", output,
                re.M) != ["short"]:
            # (a query prints the paths it finds)
            problems.append("the size index does not have the new sizes")
        problems += checkfs_damage(output + output2, 2)
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
                "look at Inode::UndoGrowth() in bfs/Inode.cpp")
        else:
            result.passed.append(f"bfs: {name}")


def run_bfs_links(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """Nobody can cut or write a symbolic link itself, and its attributes can
    still be written and cut."""
    hint = "look at open_vnode() and file_write() in vfs.cpp, and at " \
        "Inode::SetFileSize() and bfs_open() in bfs"
    image = "links.img"
    shutil.copy2(work / "volume.img", work / image)
    # 144 characters do not fit in the inode. From 136 on, the text reaches
    # where a file has its size.
    for length in (5, 135, 136, 137, 143, 144, 1000):
        name = f"a link with a target of {length} characters"
        print(f"== bfs: {name}")
        link = f"/myfs/link{length}"
        check = (f"r5link check {link} {length}", False)
        commands = [(f"r5link make {link} {length}", False), check]
        for how in ("open", "write", "size", "sizepath", "create", "hook") \
                + (("resize",) if length < 144 else ()):
            commands += [(f"r5link {how} {link} {length}", True), check]
        for size in (3000, 0, 10):
            commands.append((f"r5link attribute {link} {size}", False))
        commands += [check, ("sync", False), ("checkfs", False),
            ("quit", False)]
        problems, output = fssh_session(binary, work, env, name, commands,
            image)
        more, output2 = fssh_session(binary, work, env, name + " again",
            [check, (f"rm {link}", False), ("sync", False),
                ("checkfs", False), ("quit", False)], image)
        problems += more + checkfs_damage(output + output2, 2)
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]), hint)
        else:
            result.passed.append(f"bfs: {name}")


def run_bfs_removed_inodes(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """An inode that goes away without its blocks being freed must leave the
    list of removed inodes: the next deleted file writes into its neighbours
    in that list."""
    hint = "look at Inode::TransactionDone() and bfs_remove_vnode(): an " \
        "inode with INODE_DELETED is in Volume::RemovedInodes()"

    # A longer name needs the space of an attribute, which cannot be written to
    # a file of its own.
    name = "an attribute that cannot move"
    print(f"== bfs: {name}")
    image = "removed.img"
    shutil.copy2(work / "volume.img", work / image)
    long_name = "/myfs/" + "m" * 200
    contents = {"R5:a": b"a" * 540, "R5:b": b"b" * 540, "R5:c": b"c" * 540,
        "-": b"o" * 5000}
    checks = []

    def read(path: str, step: str) -> list:
        commands = []
        for attribute, want in contents.items():
            back = work / f"removed-{step}-{attribute[-1:]}.bin"
            back.unlink(missing_ok=True)
            commands.append((f"r5read {path} {attribute} {back.name}", False))
            checks.append((f"{attribute}, {step}", back, want))
        return commands

    commands = [(f"r5write /myfs/moved {attribute} {data[:1].decode()} 0 "
        f"{len(data)} all 0", False) for attribute, data in contents.items()]
    for how, stop in (("error", 0), ("error", 100), ("short", 100)):
        commands += [("r5write /myfs/other - o 0 5000 all 0", False),
            (f"r5rename /myfs/moved {long_name} {how} {stop}", True),
            ("rm /myfs/other", False)] + read("/myfs/moved", f"{how}{stop}")
    problems, before = fssh_session(binary, work, env, name,
        commands + [("sync", False), ("checkfs", False), ("quit", False)],
        image)
    more, output = fssh_session(binary, work, env, name + " again",
        [("checkfs", False),
        (f"r5rename /myfs/moved {long_name} all 0", False)]
        + read(long_name, "moved")
        + [("sync", False), ("checkfs", False), ("quit", False)], image)
    problems += more
    for label, back, want in checks:
        if not back.is_file() or back.read_bytes() != want:
            problems.append(f"{label}: other contents")
    problems += checkfs_damage(before + output, 3)
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]), hint)
    else:
        result.passed.append(f"bfs: {name}")

    # checkfs takes a file of a wrong type out of its folder.
    name = "checkfs removes a file"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, _ = fssh_session(binary, work, env, name + " before",
        [("r5write /myfs/wrongtype - o 0 5000 all 0", False),
        ("r5write /myfs/other - o 0 5000 all 0", False),
        ("sync", False), ("quit", False)], image)
    # struct bfs_inode in haiku/src/add-ons/kernel/file_systems/bfs/bfs.h
    data = bytearray((work / image).read_bytes())
    # (the log has a copy, which does not matter)
    inodes = [at for at in range(0, len(data), 2048)
        if data[at:at + 4] == struct.pack("<I", 0x3bbe0ad9)
        and b"\x13\0\0\0wrongtype\0" in data[at:at + 2048]]
    if not inodes:
        problems.append("did not find the inode to change")
    for at in inodes:
        mode = struct.unpack_from("<I", data, at + 20)[0]
        struct.pack_into("<I", data, at + 20, mode | 0o2000000000)
            # S_ATTR
    (work / image).write_bytes(data)
    more, output = fssh_session(binary, work, env, name,
        [("checkfs", None), ("rm /myfs/other", False), ("sync", False),
        ("checkfs", False), ("checkfs", False), ("quit", False)], image)
    problems += more
    # (the first run removes the file, the second frees its blocks)
    problems += checkfs_damage(output.split("nodes checked")[-1], 1)
    if "is of wrong type" not in output:
        problems.append("checkfs did not find the wrong type")
    if "/wrongtype" in output or len(re.findall("has wrong type", output)) > 1:
        problems.append("the file is still there")
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]), hint)
    else:
        result.passed.append(f"bfs: {name}")


def run_bfs_no_memory(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """No memory for the transaction of a command (bfs-no-memory.cpp): it fails,
    changes nothing, and the next one works (#6040)."""
    image = "nomemory.img"
    # After the sync there is no open transaction that the command could join.
    for command in ("mkdir /myfs/new", "touch /myfs/new",
            "ln -s target /myfs/new", "r5write /myfs/f - n 5000 2000 all 0",
            "r5write /myfs/f long n 0 9000 all 0",
            "r5write /myfs/f -cut n 0 10 all 0",
            "r5write /myfs/f -cut:value n 0 10 all 0",
            "r5write /myfs/f -new:value n 0 10 all 0",
            "r5rename /myfs/f /myfs/new all 0", "rm /myfs/f",
            "rm -r /myfs/folder", "mkindex -t int32 r5new"):
        name = f"no memory to start '{command.split(' all')[0]}'"
        print(f"== bfs: {name}")
        shutil.copy2(work / "volume.img", work / image)
        (work / "nomemory.bin").unlink(missing_ok=True)
        (work / "nomemory-value.bin").unlink(missing_ok=True)
        problems, output = fssh_session(binary, work, env, name, [
            ("r5write /myfs/f - o 0 5000 all 0", False),
            # (too large for the inode of the file)
            ("r5write /myfs/f value v 0 9000 all 0", False),
            ("mkdir /myfs/folder", False), ("sync", False),
            ("r5nomem 0", False), (command, True),
            ("r5nomem used", False), ("r5read /myfs/f - nomemory.bin", False),
            ("r5read /myfs/f value nomemory-value.bin", False),
            # (these only work when the command has done nothing)
            ("mkdir /myfs/new", False), ("rm -r /myfs/folder", False),
            ("mkindex -t int32 r5new", False),
            ("sync", False), ("checkfs", False), ("quit", False)], image)
        problems += checkfs_damage(output, 1)
        copy = work / "nomemory.bin"
        if not copy.exists() or copy.read_bytes() != b"o" * 5000:
            problems.append("the file has changed")
        copy = work / "nomemory-value.bin"
        if not copy.exists() or copy.read_bytes() != b"v" * 9000:
            problems.append("its attribute has changed")
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
                "look for a Transaction without IsStarted() in bfs")
        else:
            result.passed.append(f"bfs: {name}")


def run_bfs_index_taken_back(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """A search that waits while a change of an index is taken back, and reads
    the index as soon as it can (#6206). With this many names the root of the
    tree changes, and that is taken back once, too. Searches that were halfway
    go on after it, and find every name once."""
    print("== bfs: an index right after a change was taken back")
    volume = work / "names.img"
    with open(volume, "wb") as image:
        image.truncate(32 * 1024 * 1024)
    process = subprocess.run([str(binary), "--initialize", volume.name,
        "R5 test"], cwd=work, env=env, capture_output=True, text=True,
        timeout=BFS_TIMEOUT)
    if process.returncode != 0:
        result.fail("bfs, index taken back: initialize",
            process.stdout + process.stderr)
        return
    problems, output = fssh_session(binary, work, env, "index taken back", [
        ("mkdir /myfs/t", False), ("r5takenew /myfs/t file 150", False),
        ("checkfs", False), ("quit", False)], volume.name)
    problems += re.findall(r"r5takenew: .* not \d+", output)[:3]
    problems += checkfs_damage(output, 1)
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail("bfs, index taken back: " + "; ".join(problems[:4]),
            "look at Transaction::NotifyListeners()")
    else:
        result.passed.append("bfs: an index right after a change was taken back")


def run_bfs_reserved_blocks(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """The bitmap says that a part of the log is free: the mount repairs that,
    and nobody may get those blocks (#6125)."""
    name = "a part of the log is free in the bitmap"
    print(f"== bfs: {name}")
    image = "reserved.img"
    shutil.copy2(work / "volume.img", work / image)
    first, last = (byte // 2048
        for byte in bfs_log_range(work / image))
    with open(work / image, "r+b") as file:
        # 8 blocks per byte; the bitmap starts in block 1
        file.seek(2048 + first // 8 + 1)
        file.write(bytes((last - first) // 8 - 2))
    problems, output = fssh_session(binary, work, env, name, [
        ("mkdir /myfs/new", False),
        ("r5write /myfs/new/f - n 0 3000000 all 0", False), ("sync", False),
        ("checkfs", False), ("quit", False)], image)
    problems += checkfs_damage(output, 1)
    if "was not reserved" not in output:
        problems.append("the mount did not see it")
    again, output = fssh_session(binary, work, env, name + ", mount again", [
        ("ls /myfs/new", False), ("checkfs", False), ("quit", False)], image)
    problems += again + checkfs_damage(output, 1)
    if "was not reserved" in output:
        problems.append("the repair was not written")
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
            "look at BlockAllocator::_ReserveSystemBlocks()")
    else:
        result.passed.append(f"bfs: {name}")
def run_bfs_repairs(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """Damage that takes checkfs more than one run, or that it cannot repair at
    once (#6040): what it cannot do it says, and the next run does it."""
    image = "repairs.img"
    faults = work / "faults.txt"
    env = env | {"R5_WRITE_FAULTS": str(faults)}
    count = 4200

    def session(name: str, commands: list) -> tuple[list[str], str, dict]:
        faults.unlink(missing_ok=True)
        statuses: dict = {}
        problems, output = fssh_session(binary, work, env, "repair-" + name,
            commands, image, statuses)
        faults.unlink(missing_ok=True)
        return problems, output, statuses

    def finish(name: str, problems: list[str]) -> None:
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
                "look at CheckVisitor.cpp; the logs start with repair-")
        else:
            result.passed.append(f"bfs: {name}")

    def prepare(name: str, files: int) -> list[str]:
        print(f"== bfs: {name}")
        shutil.copy2(work / "volume.img", work / image)
        return session(name + ", prepare", [("mkdir /myfs/t", False)]
            + [(f"touch /myfs/t/r5-gone-{i:04}", False) for i in range(files)]
            + [("sync", False), ("quit", False)])[0]

    def clear_inodes(files: int) -> None:
        """The inodes of the files hold nothing any more."""
        data = bytearray((work / image).read_bytes())
        ag_shift = struct.unpack_from("<i", data, 512 + 76)[0]
        cleared = 0
        for at in range(0, len(data), 2048):
            magic, group, start = struct.unpack_from("<IiH", data, at)
            if magic == 0x3bbe0ad9 \
                    and ((group << ag_shift) + start) * 2048 == at \
                    and b"r5-gone-" in data[at + 72:at + 2048]:
                data[at:at + 2048] = bytes(2048)
                cleared += 1
        if cleared != files:
            raise RuntimeError(f"{cleared} of {files} inodes found")
        (work / image).write_bytes(data)

    check = [("checkfs", None), ("quit", False)]

    # One run removes at most 4096 wrong entries from an index.
    name = "more wrong entries in an index than one run removes"
    problems = prepare(name, count)
    clear_inodes(count)
    outputs = []
    for run in ("first", "second", "third"):
        more, output, statuses = session(f"{name}, {run} run", check)
        problems += more
        outputs.append((output, statuses["checkfs"]))
    if "run checkfs again" not in outputs[0][0] or outputs[0][1] == 0:
        problems.append("the first run did not say that there is more")
    if "run checkfs again" in outputs[1][0] or outputs[1][1] != 0:
        problems.append("the second run did not repair the rest")
    if outputs[2][1] != 0 or "name a node that is gone" in outputs[2][0]:
        problems.append("the third run still found something")
    finish(name, problems + checkfs_damage(outputs[2][0], 1))

    # The first block of an index is gone, or its root node: checkfs fills it
    # again from the files.
    places = {index: int(re.search(rf"^{index} \(inode = (\d+)\)",
        outputs[0][0], re.MULTILINE)[1]) * 2048
        for index in ("name", "size", "last_modified")}

    def index_tree(inode: int) -> int:
        """Where the header of this index is."""
        data = (work / image).read_bytes()
        group, start = struct.unpack_from("<iH", data, inode + 72)
        ag_shift = struct.unpack_from("<i", data, 512 + 76)[0]
        tree = ((group << ag_shift) + start) * 2048
        if struct.unpack_from("<I", data, tree)[0] != 0x69f6c2e8:
            raise RuntimeError("the header of the index was not found")
        return tree

    def damage(at: int, contents: bytes) -> None:
        with open(work / image, "r+b") as file:
            file.seek(at)
            file.write(contents)

    queries = [("query size==0", False), ("query name==r5-gone-*", False),
        ("query last_modified>0", False)]
    for broken, what, at, contents in (
            (("size",), "header", 0, bytes(1024)),
            (("name",), "header", 0, bytes(1024)),
            (("name", "size", "last_modified"), "header", 0, bytes(1024)),
            (("name",), "root node", 1024, b"\x55" * 1024)):
        name = f"no {what} in index {' and '.join(broken)}"
        problems = prepare(name, 300)
        for index in broken:
            damage(index_tree(places[index]) + at, contents)
        more, output, statuses = session(name, [("checkfs -c", None),
            ("ls /myfs/t", False), ("checkfs", False),
            ("touch /myfs/t/r5-gone-new", False), *queries, ("quit", False)])
        problems += more
        if statuses["checkfs -c"] != 0:
            problems.append(f"checkfs -c ended with {statuses['checkfs -c']}")
        for index in broken:
            if len(re.findall(rf"^{index} \(.*invalid b\+tree", output,
                    re.MULTILINE)) != 2:
                problems.append(f"index {index} was not reported twice")
        # (in every query)
        found = len(re.findall(r"^  /myfs/t/r5-gone-", output, re.MULTILINE))
        if found != 3 * 301:
            problems.append(f"the queries found {found} times a file")
        more, output, _ = session(name + ", again", [("checkfs", False),
            ("quit", False)])
        problems += more + checkfs_damage(output, 1)
        if re.search("missing from index|invalid b\\+tree", output):
            problems.append("the second run still found something")
        finish(name, problems)

    # What is in the place of the first block can be the contents of a file that
    # uses the same blocks. That must not be written over.
    name = "a file in the place of an index"
    problems = prepare(name, 20)
    tree = index_tree(places["size"])
    data = (work / image).read_bytes()
    # (the last one: the log, which comes first, has copies)
    file = max(at for at in range(0, len(data), 2048)
        if data[at:at + 4] == b"\xd9\x0a\xbe\x3b"
        and b"r5-gone-0007" in data[at + 72:at + 2048])
    run = data[places["size"] + 72:places["size"] + 80]
    damage(tree, b"r5" * 512)
    damage(file + 72, run)
    # max_direct_range, and the size
    damage(file + 72 + 96, struct.pack("<q",
        struct.unpack_from("<H", run, 6)[0] * 2048))
    damage(file + 72 + 136, struct.pack("<q", 1024))
    more, output, statuses = session(name, [("checkfs", None),
        ("r5read /myfs/t/r5-gone-0007 - repaired.bin", False),
        ("quit", False)])
    problems += more
    if statuses["checkfs"] == 0 or "something else uses its blocks" not in output:
        problems.append("checkfs did not say that it left the index alone")
    if (work / "repaired.bin").read_bytes() != b"r5" * 512 \
            or (work / image).read_bytes()[tree:tree + 1024] != b"r5" * 512:
        problems.append("the file has other contents now")
    finish(name, problems)

    # The log cannot be written, so nothing can be repaired.
    name = "checkfs on a disk that refuses the log"
    problems = prepare(name, 20)
    clear_inodes(20)
    first, last = bfs_log_range(work / image)
    more, output, statuses = session(name, [
        (lambda: faults.write_text(f"error {first} {last}\n"), None), *check])
    more2, output2, statuses2 = session(name + ", again", check)
    more3, output3, statuses3 = session(name + ", once more", check)
    problems += more + more2 + more3
    if statuses["checkfs"] == 0 or "read-only from now on" not in output:
        problems.append("the first run did not say that it failed")
    if statuses2["checkfs"] != 0 or "name a node that is gone" not in output2:
        problems.append("the second run did not repair the volume")
    if statuses3["checkfs"] != 0 or "name a node that is gone" in output3:
        problems.append("the third run still found something")
    problems += checkfs_damage(output3, 1)
    finish(name, problems)

    # A check that cannot start may not keep the next one from starting.
    name = "checkfs after a check that could not start"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, output, _ = session(name, [("r5badcheck", False),
        ("checkfs", False), ("quit", False)])
    finish(name, problems + checkfs_damage(output, 1))

    # Any program could start a repair, or change the code that starts the
    # computer.
    name = "a check, a repair and the boot block are for root only"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, output, _ = session(name, [("r5notroot", False),
        ("checkfs", False), ("quit", False)])
    problems += checkfs_damage(output, 1)
    boot = (work / image).read_bytes()[512 + 504:512 + 508]
    if boot == b"r5r5":
        problems.append("the boot block was changed for another user")
    problems += session(name, [("r5notroot boot", False), ("quit", False)])[0]
    if (work / image).read_bytes()[512 + 504:512 + 508] != b"r5r5":
        problems.append("root could not change the boot block")
    finish(name, problems)

    # A node of a folder that lost its keys still has its last child. The leaf
    # before that child has to lead to it.
    name = "a leaf that does not lead to the only child of a node without keys"
    problems = prepare(name, count)
    data = bytearray((work / image).read_bytes())
    ag_shift = struct.unpack_from("<i", data, 512 + 76)[0]
    file = next(at for at in range(0, len(data), 2048)
        if data[at:at + 4] == b"\xd9\x0a\xbe\x3b"
        and b"r5-gone-" in data[at + 72:at + 2048])
    group, start = struct.unpack_from("<iH", data, file + 44)
    folder = ((group << ag_shift) + start) * 2048

    def blocks(at: int, count: int) -> list[int]:
        """Where the nodes are that these block runs hold."""
        places: list[int] = []
        for group, start, length in struct.iter_unpack("<iHH",
                data[at:at + count * 8]):
            first = ((group << ag_shift) + start) * 2048
            places += range(first, first + length * 2048, 1024)
        return places

    # (the direct runs, and the indirect ones)
    tree = blocks(folder + 72, 12)
    for at in blocks(folder + 176, 1):
        tree += blocks(at, 128)

    def links(offset: int) -> tuple:
        """Left, right and overflow link, number of keys and their length."""
        return struct.unpack_from("<qqqHH", data, tree[offset // 1024])

    def children(offset: int) -> list[int]:
        _, _, overflow, keys, length = links(offset)
        at = tree[offset // 1024] + (28 + length + 7) // 8 * 8 + keys * 2
        return [*struct.unpack_from(f"<{keys}q", data, at), overflow]

    root = struct.unpack_from("<q", data, tree[0] + 16)[0]
    before, node = children(root)[:2]
    last, child = children(before)[-1], children(node)[-1]
    if links(child)[2] != -1 or links(last)[1] != children(node)[0]:
        problems.append("the tree of the folder looks different")
    # Only the right link of the leaf before it is wrong then.
    struct.pack_into("<HH", data, tree[node // 1024] + 24, 0, 0)
    struct.pack_into("<q", data, tree[child // 1024], last)
    (work / image).write_bytes(data)
    more, output, _ = session(name, [("checkfs -c", None), ("quit", False)])
    problems += more
    # (it can look at a folder twice)
    wrong = set(re.findall(r"node at (\d+) has wrong (\w+) link", output))
    if wrong != {(str(last), "right")}:
        problems.append(f"checkfs found {wrong}, not the leaf at {last}")
    finish(name, problems)
def run_bfs_index_errors(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """An index refuses the new size or time of a file (bfs-stopped.cpp): the old
    one was removed by then, and that half must not be written (#6149)."""
    image = "stopped.img"
    grow = "r5write /myfs/f - n 5000 2000 all 0"
    # Reading the names of so many files lets the inode of f leave memory. The
    # old number has to stay known, or it is in the index for good.
    leave = ("ls /myfs/many", False)
    again = ("r5write /myfs/f - n 0 9000 all 0", False)
    # The time gets in at the close, and the size of a file that got longer
    # when its contents are on the disk (#6124): r5saver, or a sync.
    # (name, change, what fails, size of the file, queries that find the old
    # size: r5saver puts the new one in when only the time was refused)
    cases = (
            ("the index refuses a new size", "r5size /myfs/f 1000 all 0",
                "insert 2", 1000, 1),
            ("the index refuses the time of a new size",
                "r5size /myfs/f 1000 all 0", "insert 2 1", 1000, 1),
            ("the index refuses the size after a write", grow, "insert 1 1",
                7000, 1),
            ("the index refuses the time after a write", grow, "insert 1",
                7000, 0),
            ("no transaction at the close after a write", grow,
                "start 2", 7000, 0),
            ("a transaction that fails at the close after a write", grow,
                "done 2", 7000, 0),
            ("no transaction for the size after a write", grow, "start 3",
                7000, 1),
            ("a transaction that fails for the size after a write", grow,
                "done 3", 7000, 1))
    saver = ("r5saver /myfs", None)
    # (what comes before the index takes the number, and the last size)
    retries = (("", [again], 9000), (", then sync", [("sync", False)], None),
        (", out of memory", [leave, again], 9000),
        (", out of memory, then sync", [leave, ("sync", False)], None))
    for (name, change, failure, size, old), (when, retry, last) in itertools.product(
            cases, retries):
        name += when
        last = last or size
        print(f"== bfs: {name}")
        shutil.copy2(work / "volume.img", work / image)
        problems, output = fssh_session(binary, work, env, name, [
            ("mkdir /myfs/many", False),
            *((f"touch /myfs/many/{i}", False) for i in range(20)),
            ("r5write /myfs/f - o 0 5000 all 0", False), ("sync", False),
            (f"r5fail {failure}", False), (change, False), saver,
            ("r5fail left", False), ("r5read /myfs/f - stopped.bin", False),
            ("query size==5000", False),
            # the new number gets in, and takes the old one out
            *retry, saver,
            *[(f"query size=={last}", False)] * 2, ("query size==5000", False),
            ("sync", False), ("checkfs", False), ("quit", False)], image)
        problems += checkfs_damage(output, 1)
        if (work / "stopped.bin").stat().st_size != size:
            problems.append("the file has another size")
        # (and twice with the new size)
        if output.count("  /myfs/f\n") != old + 2:
            problems.append(f"{output.count('  /myfs/f' + chr(10))} of {old + 2} "
                "queries found the file")
        if re.search("missing from index|name a node that is gone|"
                "invalid b\\+tree", output):
            problems.append("the index was not right")
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
                "look at Inode::UpdateIndices() and NoteOldIndices() in bfs")
        else:
            result.passed.append(f"bfs: {name}")

    # An index that refuses everything: sync may not try all the files, with a
    # line in the log for each. (r5size tries twice, also at its close.) When it works again they all get in.
    name = "an index that refuses every file"
    print(f"== bfs: {name}")
    shutil.copy2(work / "volume.img", work / image)
    problems, output = fssh_session(binary, work, env, name, [
        *((f"r5write /myfs/f{i} - o 0 5000 all 0", False) for i in range(20)),
        ("sync", False), ("r5fail insert 1000", False),
        *((f"r5size /myfs/f{i} 1000 all 0", False) for i in range(20)),
        ("r5fail refused 40", False), ("sync", False),
        ("r5fail refused 48", False), ("sync", False),
        ("r5fail refused 56", False), ("r5fail left", True), ("sync", False),
        ("query size==1000", False), ("sync", False), ("checkfs", False),
        ("quit", False)], image)
    problems += checkfs_damage(output, 1)
    if len(re.findall("^  /myfs/f[0-9]+$", output, re.M)) != 20:
        problems.append("not every file has its new size in the index")
    if output.count("Could not update the indices") != 16:
        problems.append("the log does not have 8 files, twice")
    if output.count("old size or date of 20 files") != 2:
        problems.append("the log does not say how many files are left")
    if re.search("missing from index|name a node that is gone|"
            "invalid b\\+tree", output):
        problems.append("the index was not right")
    if problems:
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
            "look at retry_indices() in bfs/kernel_interface.cpp")
    else:
        result.passed.append(f"bfs: {name}")


def run_bfs_two_conditions(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """A search with two conditions finds the same files, whichever of the two
    the parser takes from an index (#6264)."""
    name = "searches with two conditions"
    print(f"== bfs: {name}")
    image = "conditions.img"
    (work / "condition.bin").write_bytes(b"a" * 5000)
    shutil.copy2(work / "volume.img", work / image)
    cases = []
    for file, condition, found in (("empty", "size==0", True),
            ("empty", "size>0", False), ("empty", "size<1", True),
            ("large", "size==5000", True), ("large", "size>=5000", True),
            ("large", "size>4999", True), ("large", "size<5000", False),
            ("large", "size!=5000", False),
            ("large", "last_modified>0", True),
            ("large", "last_modified<1", False)):
        file = f"r5-condition-{file}"
        both = (f'(name=="{file}")', f"({condition})")
        cases += [(f"({first}&&{second})", file, found)
            for first, second in (both, both[::-1])]
    commands = [("touch /myfs/r5-condition-empty", False),
        ("cp :condition.bin /myfs/r5-condition-large", False),
        # The size comes in its index after the contents.
        ("r5saver /myfs", False)]
    for number, (query, _, _) in enumerate(cases):
        commands += [(f"r5say case {number}.", False), (f"query {query}", False)]
    problems, output = fssh_session(binary, work, env, name,
        commands + [("checkfs", False), ("quit", False)], image)
    for number, (query, file, found) in enumerate(cases):
        answer = output.partition(f"case {number}.\n")[2].partition("case ")[0]
        files = re.findall(r"^\s*/myfs/(\S+)\s*$", answer, re.M)
        if files != ([file] if found else []):
            problems.append(f"{query} finds {files}")
    if problems:
        print(output[-6000:])
        print("   " + "\n   ".join(problems))
        result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
            "look at Equation::Match() in file_systems/QueryParser.h")
    else:
        result.passed.append(f"bfs: {name}")


def run_bfs_two_names(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """An entry leads to nothing, and a file has that name in its inode. checkfs
    removes the entry only when the file is there under another name (#6040)."""
    image = "names.img"
    for name, lost in (("a file has the name of an entry without a file", False),
            ("a lost file has the name of an entry without a file", True)):
        print(f"== bfs: {name}")
        shutil.copy2(work / "volume.img", work / image)
        problems, _ = fssh_session(binary, work, env, name + ", prepare", [
            ("mkdir /myfs/t", False), ("mkdir /myfs/u", False),
            ("r5write /myfs/t/r5-name-aa - a 0 5000 all 0", False),
            ("r5write /myfs/t/r5-name-bb - b 0 5000 all 0", False),
            ("sync", False), ("quit", False)], image)
        with open(work / image, "r+b") as file:
            data = file.read()
            first = bfs_inode_offset(work / image, "r5-name-aa")
            second = bfs_inode_offset(work / image, "r5-name-bb")
            file.seek(first)
            file.write(bytes(2048))
            inode = data[second:second + 2048]
            file.seek(second)
            file.write(inode.replace(b"r5-name-bb\0", b"r5-name-aa\0"))
            if lost:
                # its entry leads to the block without an inode as well
                log_first, log_last = bfs_log_range(work / image)
                nodes = [at for at in range(0, len(data), 1024)
                    if not log_first <= at <= log_last
                    and b"r5-name-aar5-name-bb" in data[at:at + 1024]
                    and struct.pack("<q", second // 2048) in data[at:at + 1024]]
                # (a block that is free can have an older copy)
                if not nodes:
                    problems.append("the node of the folder was not found")
                for at in nodes:
                    file.seek(at)
                    file.write(data[at:at + 1024].replace(
                        struct.pack("<q", second // 2048),
                        struct.pack("<q", first // 2048)))
        more, output = fssh_session(binary, work, env, name, [
            ("checkfs", None), ("ls /myfs/t", False), ("checkfs", None),
            ("quit", False)], image)
        problems += more
        kept = output.count('"r5-name-aa" is left alone')
        if kept != (2 if lost else 0):
            problems.append(f"{kept} of 2 runs left the entry alone")
        if (" r5-name-bb\n" in output) == lost:
            problems.append("the file is " + ("" if lost else "not ")
                + "in the folder")
        if not lost:
            # (the second run finds nothing to do any more)
            problems += checkfs_damage(output.split("r5-name-bb\n")[-1], 1)
        if (work / image).read_bytes()[second + 24:second + 1024].count(
                b"r5-name-") != 1:
            problems.append("the inode of the file is gone")
        if problems:
            print(output[-6000:])
            print("   " + "\n   ".join(problems))
            result.fail(f"bfs: {name}: " + "; ".join(problems[:8]),
                "look at CheckVisitor::_MayRemoveEntry()")
        else:
            result.passed.append(f"bfs: {name}")


def run_bfs_no_block(binary: pathlib.Path, work: pathlib.Path,
        env: dict, result: Result) -> None:
    """Each block in turn that a new folder or index needs cannot be had
    (bfs-no-block.cpp): it is not made with a part missing (#5909)."""
    image = "noblock.img"
    for command, check in (
            ("mkdir /myfs/new", "touch /myfs/new/file"),
            ("mkindex -t int32 r5new", None)):
        name = f"no block for '{command}'"
        print(f"== bfs: {name}")
        failures: list[str] = []
        skip = 0
        while True:
            shutil.copy2(work / "volume.img", work / image)
            statuses: dict = {}
            commands = [("sync", False), (f"r5noblock {skip}", False),
                (command, None), ("r5noblock used", None)]
            if check is not None:
                # works when there is a folder, and only then
                commands.append((check, None))
            problems, output = fssh_session(binary, work, env, name, commands
                + [("sync", False), ("checkfs", False), ("quit", False)],
                image, statuses)
            problems += checkfs_damage(output, 1)
            made = statuses.get(command) == 0
            if check is not None and (statuses.get(check) == 0) != made:
                problems.append("made: " + str(made)
                    + ", but the check says otherwise")
            failures += [f"block {skip}: {problem}" for problem in problems]
            if statuses.get("r5noblock used", 0) != 0 or skip == 100:
                break
            skip += 1
        print(f"   {skip} blocks")
        if skip < 5 or skip == 100:
            failures.append(f"{skip} blocks: the test does not work")
        if failures:
            print("   " + "\n   ".join(failures))
            result.fail(f"bfs: {name}: " + "; ".join(failures[:8]),
                "look at BPlusTree::SetTo() and InodeAllocator::CreateTree()")
        else:
            result.passed.append(f"bfs: {name}")


def check(label: str, test, hint: str):
    """A part of one test. test(work, env) returns the problems."""
    def run(work: pathlib.Path, env: dict, result: Result) -> None:
        print(f"== {label}")
        problems = test(work, env)
        if problems:
            print("   " + "\n   ".join(problems))
            result.fail(f"{label}: " + "; ".join(problems[:8]), hint)
        else:
            result.passed.append(label)
    return label, run


def run_part(name: str, run, folder: pathlib.Path, volume: pathlib.Path,
        env: dict) -> None:
    """One part, in a process of its own. The result is in result.pickle."""
    result = Result()
    output = os.open(folder / "output.txt", os.O_WRONLY | os.O_CREAT)
    os.dup2(output, 1)
    os.dup2(output, 2)
    try:
        shutil.copy2(volume, folder / "volume.img")
        run(folder, dict(env), result)
    except Exception:
        result.fail(f"{name}: " + traceback.format_exc(), "see the line above")
    sys.stdout.flush()
    (folder / "result.pickle").write_bytes(pickle.dumps(result))


def part_result(name: str, work: pathlib.Path, exit_code: int) -> Result:
    try:
        return pickle.loads((work / "result.pickle").read_bytes())
    except (OSError, EOFError, pickle.UnpicklingError):
        said = Result()
        said.fail(f"{name}: the test itself stopped, exit code {exit_code}",
            "see the output above")
        return said


def run_side_by_side(parts: list, volume: pathlib.Path, folder: pathlib.Path,
        env: dict, workers: int, result: Result) -> None:
    """parts: (name, run(work, env, result)). They need nothing of each other,
    and each has a folder of its own with a copy of the volume. The output of a
    part is printed in one piece, and its folder stays when something failed."""
    clean(folder)
    waiting = []
    for number, (name, run) in enumerate(parts):
        words = re.sub(r"\W+", "-", name).strip("-")
        work = folder / f"{number:03}-{words[:60]}"
        work.mkdir(parents=True)
        waiting.append((number, name, run, work))
    results = {}
    running = {}
    # A process per part: a test can change what is global in its module. Only
    # this thread starts them, while no other thread runs. A Pool starts them
    # from a thread of its own; a lock that was held at that moment stays
    # locked in the new process, which then waits for ever.
    context = multiprocessing.get_context("fork")
    waiting.reverse()
    while waiting or running:
        while waiting and len(running) < workers:
            number, name, run, work = waiting.pop()
            sys.stdout.flush()
            process = context.Process(target=run_part,
                args=(name, run, work, volume, env))
            process.start()
            running[process.sentinel] = (process, number, name, work)
        for sentinel in multiprocessing.connection.wait(list(running)):
            process, number, name, work = running.pop(sentinel)
            process.join()
            said = part_result(name, work, process.exitcode)
            process.close()
            results[number] = said
            output = work / "output.txt"
            if output.exists():
                print(output.read_text(errors="replace").rstrip(), flush=True)
            if said.failures:
                said.failures = [f"{failure}\n    -> the files are in {work}"
                    for failure in said.failures]
            else:
                clean(work)
    for number in sorted(results):
        result.passed += results[number].passed
        result.failures += results[number].failures
        result.commands += results[number].commands


def bfs_parts(binary: pathlib.Path, build: pathlib.Path, cc: str, cxx: str,
        workers: int) -> list:
    """What can run side by side. The ones that take long come first."""
    host = sys.modules[__name__]
    parts = removed_pages.parts(host, build, cc, cxx, max(workers // 4, 2))
    parts += [(test.__name__, functools.partial(test, binary)) for test in (
        run_bfs_repairs, run_bfs_write_faults, run_bfs_removed_inodes,
        run_bfs_short_writes, run_bfs_attribute_pieces,
        run_bfs_attribute_search, run_bfs_attribute_index_errors,
        run_bfs_part_of_disk, run_bfs_cut_and_stopped, run_bfs_no_memory,
        run_bfs_two_conditions, run_bfs_two_names, run_bfs_no_block,
        run_bfs_links, run_bfs_reserved_blocks, run_bfs_index_taken_back,
        run_bfs_index_errors, run_bfs_initialize_error,
        run_bfs_initialize_small)]
    parts += bfs_log.parts(host, binary)
    parts += bfs_index.parts(host, binary)
    parts += bfs_damaged_index.parts(host, binary)
    parts += bfs_sizes.parts(host, binary)
    return parts


def run_bfs(binary: pathlib.Path, build: pathlib.Path, parts: list,
        workers: int, result: Result) -> None:
    work = build / "bfs" / "run"
    clean(work)
    (work / "tree" / "sub").mkdir(parents=True)
    env = sanitizer_env(build)
    # Fixed content, so a failure can be repeated.
    big = bytes((i * 131 + (i >> 8) * 7) & 0xff for i in range(300_000))
    (work / "big.bin").write_bytes(big)
    (work / "small.txt").write_text("hello from the R5 host test\n")
    for i in range(TREE_FILES):
        (work / "tree" / "sub" / f"file{i}.txt").write_text(f"file {i}\n" * i)
    with open(work / "volume.img", "wb") as image:
        image.truncate(64 * 1024 * 1024)
    hint = ("read the report above; a sanitizer report names the file and "
        "line. A known old bug goes in scripts/quality/lsan.supp or "
        "ubsan.supp with its issue number, nothing else")

    print("== bfs: initialize a 64 MiB volume")
    try:
        process = subprocess.run([str(binary), "--initialize", "volume.img",
            "R5 test", "block_size 2048"], cwd=work,
            env=env, capture_output=True, text=True, timeout=BFS_TIMEOUT)
    except subprocess.TimeoutExpired:
        result.fail(f"bfs: initialize: timed out after {BFS_TIMEOUT} s",
            "look for a hang in BFS's initialization")
        return
    output = process.stdout + process.stderr
    print(output.rstrip())
    problems = [m.rstrip(":") for m in SANITIZER_MARKERS if m in output]
    if process.returncode != 0:
        problems.insert(0, f"exit status {process.returncode}")
    if problems:
        result.fail("bfs: initialize: " + ", ".join(problems), hint)
        return

    outputs = []
    for name, commands in BFS_SESSIONS:
        print(f"== bfs: {name}")
        problems, output = fssh_session(binary, work, env, name, commands)
        print(output.rstrip())
        if problems:
            result.fail(f"bfs: {name}: " + "; ".join(problems), hint)
            return
        outputs.append(output)

    damage = []
    if "/myfs/a/small.txt" not in outputs[0]:
        damage.append("the query by name did not find small.txt")
    found = set(re.findall(r"/myfs/tree/sub/(file\d+\.txt)", outputs[0]))
    if len(found) != TREE_FILES:
        damage.append(f"the query found {len(found)} of the {TREE_FILES} "
            "tree files")
    if (work / "back.bin").read_bytes() != big:
        damage.append("big.bin read back differs")
    if (work / "small.back").read_bytes() != (work / "small.txt").read_bytes():
        damage.append("small.txt read back differs")
    for i in range(TREE_FILES):
        name = pathlib.Path("sub") / f"file{i}.txt"
        copy = work / "tree.back" / name
        if not copy.is_file() or copy.read_bytes() \
                != (work / "tree" / name).read_bytes():
            damage.append(f"tree/{name.as_posix()} read back differs or is "
                "missing")
            break
    damage += checkfs_damage("".join(outputs), 3)
    if damage:
        result.fail("bfs: " + "; ".join(damage), "BFS lost or changed data; "
            "run scripts/quality/host-tests.py --only bfs and look in "
            "generated/quality/bfs/run")
        return
    result.passed.append("bfs: bfs_shell volume test")
    print(f"== bfs: the first volume is right, now {len(parts)} parts side "
        "by side")
    run_side_by_side(parts, work / "volume.img", build / "bfs" / "parts", env,
        workers, result)


# #pragma mark - ext2


def build_ext2(build: pathlib.Path, cxx: str, workers: int,
        result: Result) -> pathlib.Path | None:
    """Needs what build_bfs() left: the staged tree and fs_shell's objects."""
    haiku_part = pathlib.Path("src/add-ons/kernel/file_systems/ext2")
    folder = build / "ext2"
    source = folder / "source"
    stand_ins = folder / "headers"
    objects = folder / "obj"
    clean(folder)
    objects.mkdir(parents=True)
    # R5's copies over the Haiku files
    shutil.copytree(ROOT / "haiku" / haiku_part, source)
    origin = {str(source / f.name): f"haiku/{haiku_part}/{f.name}"
        for f in source.iterdir()}
    for overlay in ("rest", "kernel"):
        for file in (ROOT / "distro" / overlay / haiku_part).glob("*"):
            shutil.copy2(file, source)
            origin[str(source / file.name)] = str(file.relative_to(ROOT))

    h = build / "bfs" / "tree" / "headers"
    shared = build / "bfs" / "tree" / "src/add-ons/kernel/file_systems/shared"
    for name in ext2_volume.WRAPPED_HEADERS:
        header = stand_ins / name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.write_text('#include "ext2_host.h"\n')
    for name in ("VectorSet", "Vector", "MallocFreeAllocator", "Constructor",
            "KernelUtilsOrder", "TypeOperation"):
        shutil.copy2(h / "private/kernel/util" / f"{name}.h",
            stand_ins / "util")

    fs_shell = build / "bfs" / "tree" / "src/tools/fs_shell"
    fssh_headers = [f"-I{p}" for p in (h / "build", h / "build/os",
        h / "build/os/support", h / "private/fs_shell", h / "private/shared",
        h / "private/storage", h / "private", fs_shell)]
    includes = [f"-I{p}" for p in (stand_ins, stand_ins / "util", source,
        shared, h / "private/file_systems", ext2_volume.SHELL)]
    # As system headers: fs_shell gives the C library's macros other values,
    # and each of those is a warning in every file.
    includes += [flag.replace("-I", "-isystem", 1) for flag in fssh_headers]
    base = [cxx, "-c", *SANITIZE, "-Wno-multichar", "-DFS_SHELL=1",
        "-DHAIKU_BUILD_COMPATIBILITY_H", "-D__STRICT_ANSI__",
        *(f"-D{d}" for d in HOST_DEFINES), *warning_flags(False, False)]

    def path_map(path: str) -> str:
        return origin.get(path, path)

    jobs = []
    for file in [*sorted(source.glob("*.cpp")),
            *(shared / f"{n}.cpp" for n in ("DeviceOpener", "crc32",
                "CRCTable"))]:
        if file.name == "crc_table.cpp":
            # Not in the Jamfile: it is the program that made the table.
            continue
        jobs.append((base + ["-std=gnu++17", "-fno-rtti", "-fpermissive",
            "-include", "ext2_host.h", *includes, str(file),
            "-o", str(objects / f"{file.stem}.o")], folder,
            path_map(str(file))))
    commands = ext2_volume.SHELL / "commands.cpp"
    jobs.append((base + ["-std=gnu++11", *fssh_headers, str(commands),
        "-o", str(objects / "commands.o")], folder,
        str(commands.relative_to(ROOT))))
    print(f"== ext2: compiling {len(jobs)} files")
    if not compile_all(jobs, result, path_map, workers):
        return None
    binary = folder / "ext2_shell"
    bfs_objects = build / "bfs" / "obj"
    parts = [*objects.glob("*.o"), *bfs_objects.glob("fs_*.o"),
        *bfs_objects.glob("libroot_*.o")]
    status, output = run_compile([cxx, *SANITIZE,
        *sorted(str(o) for o in parts), "-Wl,--wrap=fssh_file_cache_write,"
        "--wrap=_ZN11Transaction4DoneEb", "-o", str(binary), "-lpthread"], folder)
    if status != 0:
        print(output)
        result.fail("link ext2_shell", "see the linker error above")
        return None
    return binary


def run_ext2(build: pathlib.Path, cc: str, cxx: str, workers: int,
        built_bfs: bool, result: Result) -> None:
    haiku_ext2 = ROOT / "haiku/src/add-ons/kernel/file_systems/ext2"
    reason = ext2_volume.missing() if haiku_ext2.is_dir() \
        else f"{haiku_ext2.relative_to(ROOT)} is not in this tree"
    if reason is not None:
        print(f"== ext2: {reason}, skipped")
        return
    if not built_bfs and build_bfs(build, cc, cxx, workers, result) is None:
        return
    binary = build_ext2(build, cxx, workers, result)
    if binary is None:
        return
    count, problems = ext2_volume.run(binary, build / "ext2" / "run",
        sanitizer_env(build), workers)
    for problem in problems:
        result.fail(f"ext2: {problem}", "the volume, the log and e2fsck.txt "
            "are in ext2/run in the build folder")
    if not problems:
        result.passed.append(f"ext2: {count} rename and removal cases")


# #pragma mark - installcore


def build_installcore(build: pathlib.Path, cc: str, cxx: str, workers: int,
        result: Result) -> None:
    folder = ROOT / "distro" / "installcore"
    if not folder.is_dir():
        print("== installcore: distro/installcore is not in this tree, skipped")
        return
    objects = build / "installcore"
    clean(objects)
    objects.mkdir(parents=True)
    includes = [f"-I{folder}", f"-I{ROOT / 'distro'}"]
    monocypher = ROOT / "distro" / "security" / "monocypher"
    jobs = []
    for source in sorted(folder.glob("*.cpp")):
        jobs.append(([cxx, "-c", "-std=c++17", *SANITIZE,
            *warning_flags(True, False), *includes, str(source.relative_to(ROOT)),
            "-o", str(objects / f"{source.stem}.o")], ROOT,
            str(source.relative_to(ROOT))))
    if (monocypher / "monocypher.c").exists():
        # Third-party (CC0/BSD-2): built, but without the R5 warning set.
        jobs.append(([cc, "-c", "-std=c99", *SANITIZE,
            str((monocypher / "monocypher.c").relative_to(ROOT)),
            "-o", str(objects / "monocypher.o")], ROOT,
            "distro/security/monocypher/monocypher.c"))
    print(f"== installcore: compiling {len(jobs)} files")
    if not compile_all(jobs, result, lambda p: p, workers):
        return
    tests = sorted((folder / "tests").glob("*.cpp")) \
        if (folder / "tests").is_dir() else []
    if not tests:
        result.passed.append("installcore: compiles (no tests in "
            "distro/installcore/tests yet)")
        return
    library = [str(o) for o in sorted(objects.glob("*.o"))]
    for test in tests:
        binary = objects / test.stem
        status, output = run_compile([cxx, "-std=c++17", *SANITIZE,
            *warning_flags(True, False), *includes,
            str(test.relative_to(ROOT)), *library, "-o", str(binary)], ROOT)
        if status != 0:
            print(output)
            compiler_errors_to_annotations(output, lambda p: p)
            result.fail(f"compile {test.relative_to(ROOT)}",
                "fix the compiler error above")
            continue
        run_one(binary, [], str(test.relative_to(ROOT)), build, result)


# #pragma mark - scripts


def run_one(binary: pathlib.Path, args: list[str], label: str,
        build: pathlib.Path, result: Result) -> None:
    try:
        process = subprocess.run([str(binary), *args], cwd=ROOT,
            env=sanitizer_env(build), capture_output=True, text=True,
            timeout=300)
    except subprocess.TimeoutExpired:
        result.fail(f"{label}: timed out after 300 s", "look for a hang")
        return
    output = (process.stdout + process.stderr).rstrip()
    sanitizer = any(m in output for m in ("ERROR: AddressSanitizer",
        "ERROR: LeakSanitizer", "runtime error:"))
    if process.returncode != 0 or sanitizer:
        print(output)
        what = "sanitizer report" if sanitizer \
            else f"exit status {process.returncode}"
        result.fail(f"{label}: {what}", "read the output above; the test "
            "names the case that failed, a sanitizer report names the line")
        return
    last = output.splitlines()[-1] if output else ""
    print(f"   {label}: {last[:120]}")
    result.passed.append(label)


def build_scripts(build: pathlib.Path, cc: str, cxx: str, workers: int,
        result: Result) -> None:
    objects = build / "scripts"
    clean(objects)
    objects.mkdir(parents=True)
    jobs = []
    links = []
    compiled = set()
    plan = []
    for entry in HOST_TESTS:
        source, includes = entry[0], entry[1]
        args = entry[2] if len(entry) > 2 else []
        others = [str(path.relative_to(ROOT)) for pattern in entry[3:4]
            for part in pattern for path in sorted(ROOT.glob(part))]
        flags = entry[4] if len(entry) > 4 else []
        is_c = source.endswith(".c")
        binary = objects / pathlib.Path(source).stem
        if others:
            # Each file on its own: clang-tidy cannot read a command with
            # more than one source.
            folder = objects / "parts" / includes[0].replace("/", "_")
            folder.mkdir(parents=True, exist_ok=True)
            parts = [folder / f"{pathlib.Path(part).stem}.o"
                for part in (source, *others)]
            for part, target in zip((source, *others), parts):
                if target not in compiled:
                    compiled.add(target)
                    c_part = part.endswith(".c")
                    # (a library in C is someone else's, its warnings too)
                    jobs.append(([cc if c_part else cxx, "-c",
                        "-std=gnu11" if c_part else "-std=gnu++17",
                        *SANITIZE, *flags,
                        *(["-w"] if c_part and part != source
                            else warning_flags(True, c_part)),
                        *[f"-I{i}" for i in includes], part, "-o",
                        str(target)], ROOT, part))
            links.append(([cxx, *SANITIZE, *map(str, parts), "-o",
                str(binary), "-lpthread", "-lm"], ROOT, f"{source} (link)"))
            plan.append((binary, args, source))
            continue
        command = [cc if is_c else cxx,
            "-std=gnu11" if is_c else "-std=gnu++17", *SANITIZE,
            *warning_flags(True, is_c), *[f"-I{i}" for i in includes],
            source, "-o", str(binary), "-lpthread", "-lm"]
        jobs.append((command, ROOT, source))
        plan.append((binary, args, source))
    print(f"== scripts: compiling {len(plan)} host tests")
    if compile_all(jobs, result, lambda p: p, workers):
        compile_all(links, result, lambda p: p, workers)
    for binary, args, source in plan:
        if binary.exists():
            run_one(binary, args, source, build, result)
    if NOT_RUN:
        print("== scripts: not run")
    for source, why in NOT_RUN:
        print(f"   {source}: {why}")


def apps_tests() -> list[tuple]:
    """The tests of the r5-apps checkout at ROOT, as in HOST_TESTS."""
    tests = []
    for test in json.loads((ROOT / "host-tests.json").read_text("utf-8")):
        includes = [str(R5OS / i[5:]) if i.startswith("r5os:") else i
            for i in test["includes"]]
        tests.append((test["source"], includes, [], test.get("others", [])))
    return tests


def main() -> int:
    global ROOT, HOST_TESTS, NOT_RUN
    parser = argparse.ArgumentParser(description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", default="bfs,ext2,installcore,scripts",
        help="comma-separated groups (default: all)")
    parser.add_argument("--apps", action="store_true",
        help="the current folder is a checkout of r5-apps")
    parser.add_argument("--part", default="",
        help="only the BFS tests with this in their name")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    args = parser.parse_args()
    if args.apps:
        ROOT = pathlib.Path.cwd().resolve()
        HOST_TESTS, NOT_RUN = apps_tests(), []
        args.only = "scripts"

    cc = os.environ.get("CC", "gcc")
    cxx = os.environ.get("CXX", "g++")
    build = pathlib.Path(args.build_dir
        or ROOT / "generated" / "quality").resolve()
    build.mkdir(parents=True, exist_ok=True)
    result = Result()
    groups = [g.strip() for g in args.only.split(",") if g.strip()]

    built_bfs = False
    for group in groups:
        if group == "bfs":
            binary = build_bfs(build, cc, cxx, args.jobs, result)
            built_bfs = binary is not None
            if binary is not None:
                parts = [part for part in bfs_parts(binary, build, cc, cxx,
                    args.jobs) if args.part in part[0]]
                run_bfs(binary, build, parts, args.jobs, result)
            attribute_memory.run(build, cxx, SANITIZE, run_compile, result)
        elif group == "ext2":
            run_ext2(build, cc, cxx, args.jobs, built_bfs, result)
        elif group == "installcore":
            build_installcore(build, cc, cxx, args.jobs, result)
        elif group == "scripts":
            build_scripts(build, cc, cxx, args.jobs, result)
        else:
            parser.error(f"unknown group {group}")

    (build / "compile_commands.json").write_text(
        json.dumps(result.commands, indent=1))

    print()
    print(f"passed: {len(result.passed)}")
    for name in result.passed:
        print(f"   ok  {name}")
    if result.failures:
        print(f"FAILED: {len(result.failures)}")
        for failure in result.failures:
            print(f"   {failure}")
            if github():
                print("::error title=host test::"
                    + escape_data(failure.splitlines()[0]))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
