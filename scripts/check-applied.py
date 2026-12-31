#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Check that every file of distro/kernel is in the Haiku tree.

apply-kernel-bugs.py has a list of the files that it copies. A file that is
not in that list was left out of the build without a word: files of three pull
requests were, and one older file for a month. This runs after all apply
scripts. Usage:

    check-applied.py [HAIKU TREE]
"""
from __future__ import annotations

import pathlib
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
SOURCE = pathlib.Path(__file__).resolve().parents[1] / "distro" / "kernel"
# The folders of distro/kernel that have the same path in the Haiku tree. The
# others are installed under another path.
FOLDERS = ("build", "headers", "src")
# file: why it is not installed
NOT_INSTALLED = {
    "src/add-ons/kernel/file_systems/exfat/exfat_host.cpp":
        "only for scripts/exfat-write-test.sh",
    "src/bin/Jamfile":
        "installed, and other apply scripts add their programs to it",
    "src/kits/package/hpkg/PackageFileHeapAccessorBase.cpp":
        "never built, has to be measured first (#6212)",
}


def content(path: pathlib.Path) -> bytes:
    return path.read_bytes().replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def main() -> int:
    missing = []
    for folder in FOLDERS:
        for path in sorted((SOURCE / folder).rglob("*")):
            relative = path.relative_to(SOURCE).as_posix()
            if not path.is_file() or path.suffix == ".license" \
                    or relative in NOT_INSTALLED:
                continue
            installed = HAIKU / relative
            if not installed.is_file():
                missing.append(f"{relative}: not there")
            elif content(installed) != content(path):
                missing.append(f"{relative}: other contents")
    if missing:
        print("These files of distro/kernel are not in the tree that is built. "
            "Add them to the list in scripts/apply-kernel-bugs.py:",
            file=sys.stderr)
        for line in missing:
            print(f"   {line}", file=sys.stderr)
        return 1
    print("every file of distro/kernel is installed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
