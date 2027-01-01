#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Appsolutely, R5's app store (docs/design/APPSOLUTELY.md). Idempotent
copy of distro/apps/appsolutely (the window and the HaikuDepot engine in
haikudepot/) into src/apps/appsolutely of the Haiku tree, its Jam
SubInclude, its line in the regular image's app list, and the HaikuPorts
repository info with priority 10 (P1). HaikuDepot itself is left out
of the image by distro/desktop/build/jam/packages/Haiku."""
from __future__ import annotations

import pathlib
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[1] / "haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "apps" / "appsolutely"
REPOSITORY_INFOS = SRC / "repository_infos"

# Folders of SRC that are not sources of the program.
NOT_COPIED = {"repository_infos"}
TEXT_SUFFIXES = {".cpp", ".h", ".rdef", ".json", ".py", ".mustache", ".md", ""}


def line_once(path: pathlib.Path, line: str, anchor: str, tag: str,
        end: str | None = None) -> None:
    """`line` once in the part of the file from `anchor` to `end` (the
    whole rest of the file when `end` is None), added after `anchor`;
    extra copies in that part are removed (as apply-doubles.py does)."""
    text = path.read_text(encoding="utf-8")
    start = text.find(anchor)
    if start < 0:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    stop = len(text) if end is None else text.find(end, start)
    if stop < 0:
        raise SystemExit(f"end of block not found in {path} ({tag})")
    part = text[start:stop]
    count = part.count(line)
    if count == 1:
        print(f"already {path.name} ({tag})")
        return
    if count > 1:
        first = part.index(line) + len(line)
        part = part[:first] + part[first:].replace(line, "")
        print(f"removed {count - 1} extra lines from {path.name} ({tag})")
    else:
        part = anchor + line + part[len(anchor):]
        print(f"patched {path.name} ({tag})")
    path.write_text(text[:start] + part + text[stop:], encoding="utf-8")


def copy_file(source: pathlib.Path, target: pathlib.Path) -> bool:
    data = source.read_bytes()
    if source.suffix in TEXT_SUFFIXES:
        data = data.replace(b"\r\n", b"\n")
    if target.is_file() and target.read_bytes() == data:
        return False
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return True


def copy_sources() -> None:
    dest = HAIKU / "src" / "apps" / "appsolutely"
    count = 0
    for path in sorted(SRC.rglob("*")):
        if not path.is_file():
            continue
        relative = path.relative_to(SRC)
        if relative.parts[0] in NOT_COPIED or "__pycache__" in relative.parts:
            continue
        if copy_file(path, dest / relative):
            count += 1
    print(f"copied {count} appsolutely files")


def copy_repository_infos() -> None:
    dest = HAIKU / "src" / "data" / "repository_infos"
    if not dest.is_dir():
        raise SystemExit(f"missing {dest}")
    count = 0
    for path in sorted(REPOSITORY_INFOS.iterdir()):
        if path.is_file() and copy_file(path, dest / path.name):
            count += 1
    print(f"copied {count} repository infos")


def patch_jams() -> None:
    line_once(HAIKU / "src" / "apps" / "Jamfile",
        "HaikuSubInclude appsolutely ;\n", "HaikuSubInclude aboutsystem ;\n",
        "appsolutely jam")
    regular = HAIKU / "build" / "jam" / "images" / "definitions" / "regular"
    line_once(regular, "\tAppsolutely\n",
        "SYSTEM_APPS += [ FFilterByBuildFeatures\n\tActivityMonitor\n",
        "Appsolutely SYSTEM_APPS", end="] ;")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    copy_repository_infos()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
