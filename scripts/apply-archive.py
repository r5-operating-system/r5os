#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""A zip as a folder (docs/design/TRACKER-2027.md, 3a). Idempotent copy of
distro/archive into the Haiku tree, its Jam SubIncludes, the archivefs
package and the image lists. Copy only, no string patch of Haiku C++.

- distro/archive (Jamfile, R5Archive.*) -> src/libs/r5archive, and
  R5Archive.h in headers/os/storage: libr5archive.so, both images
- distro/archive/add-ons                -> src/add-ons/archive (the zip
                                           add-on, in the base package; tar,
                                           7z, rar and cab on libarchive, in
                                           archive_formats.hpkg)
- distro/archive/archivefs              -> src/add-ons/kernel/file_systems/
                                           archivefs (archivefs.hpkg)
- distro/archive/build, src             -> build/jam/packages/ArchiveFS,
                                           ArchiveFormats and the package
                                           infos

Runs after apply-smb.py and apply-writan.py, whose lines it follows.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "archive"


def copy_file(source: pathlib.Path, target: pathlib.Path) -> bool:
    data = source.read_bytes().replace(b"\r\n", b"\n")
    if target.is_file() and target.read_bytes() == data:
        return False
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return True


def copy_tree(source: pathlib.Path, target: pathlib.Path) -> int:
    if not source.is_dir():
        raise SystemExit(f"missing {source}")
    count = 0
    for path in sorted(source.rglob("*")):
        if path.is_file() and copy_file(path, target / path.relative_to(source)):
            count += 1
    return count


def copy_sources() -> None:
    count = 0
    library = HAIKU / "src" / "libs" / "r5archive"
    for name in ("Jamfile", "R5Archive.cpp", "R5Archive.h"):
        if copy_file(SRC / name, library / name):
            count += 1
    if copy_file(SRC / "R5Archive.h",
            HAIKU / "headers" / "os" / "storage" / "R5Archive.h"):
        count += 1
    count += copy_tree(SRC / "add-ons", HAIKU / "src" / "add-ons" / "archive")
    count += copy_tree(SRC / "archivefs",
        HAIKU / "src" / "add-ons" / "kernel" / "file_systems" / "archivefs")
    count += copy_tree(SRC / "build", HAIKU / "build")
    count += copy_tree(SRC / "src", HAIKU / "src")
    print(f"copied {count} Archive Kit files")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if text.count(line) == 1:
        print(f"already {path.name} ({tag})")
        return
    if text.count(line) > 1:
        raise SystemExit(f"{path}: {line.strip()!r} appears {text.count(line)} times")
    if text.count(anchor) != 1:
        raise SystemExit(f"pattern not found once in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def patch_jams() -> None:
    insert_after(HAIKU / "src" / "libs" / "Jamfile",
        "SubInclude HAIKU_TOP src libs r5spell ;\n",
        "SubInclude HAIKU_TOP src libs r5archive ;\n", "r5archive jam")
    insert_after(HAIKU / "src" / "add-ons" / "Jamfile",
        "SubInclude HAIKU_TOP src add-ons accelerants ;\n",
        "SubInclude HAIKU_TOP src add-ons archive ;\n", "archive add-ons jam")
    insert_after(HAIKU / "src" / "add-ons" / "kernel" / "file_systems" / "Jamfile",
        "SubInclude HAIKU_TOP src add-ons kernel file_systems userlandfs ;\n",
        "SubInclude HAIKU_TOP src add-ons kernel file_systems archivefs ;\n",
        "archivefs jam")
    insert_after(HAIKU / "build" / "jam" / "repositories" / "Haiku",
        "\t\tsmbfs\n", "\t\tarchivefs\n", "haiku repository")
    insert_after(HAIKU / "build" / "jam" / "HaikuPackages",
        "\tSMBFS\n", "\tArchiveFS\n", "package rules")
    # tar, 7z, rar and cab (#4973 to #4976): their own package, as it needs
    # libarchive.
    insert_after(HAIKU / "build" / "jam" / "repositories" / "Haiku",
        "\t\tarchivefs\n", "\t\tarchive_formats\n",
        "haiku repository (formats)")
    insert_after(HAIKU / "build" / "jam" / "HaikuPackages",
        "\tArchiveFS\n", "\tArchiveFormats\n", "package rules (formats)")
    definitions = HAIKU / "build" / "jam" / "images" / "definitions"
    for profile in ("regular", "minimum"):
        insert_after(definitions / profile, "\t\t\tlibr5spell.so\n",
            "\t\t\tlibr5archive.so\n", "libr5archive.so on " + profile)


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
