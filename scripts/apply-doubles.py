#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Doubles, the sliding number game (docs/design/DOUBLES.md). Idempotent
copy of distro/apps/doubles into the Haiku tree, its Jam SubInclude, and
its line in the regular image's app list. The Games folder of the Deskbar
menu is in distro/desktop/build/jam/packages/Haiku."""
from __future__ import annotations

import pathlib
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[1] / "haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "apps" / "doubles"


def line_once(path: pathlib.Path, line: str, anchor: str, tag: str,
        end: str | None = None) -> None:
    """`line` once in the part of the file from `anchor` to `end` (the
    whole rest of the file when `end` is None), added after `anchor`;
    extra copies in that part are removed (as apply-cpuinfo.py does)."""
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


def copy_sources() -> None:
    # Only the files the build needs: not shaders/ (make-shaders.sh turns
    # them into doubles_spv.h) and not tests/ (a host test).
    dest = HAIKU / "src" / "apps" / "doubles"
    dest.mkdir(parents=True, exist_ok=True)
    count = 0
    for path in sorted(SRC.iterdir()):
        if not path.is_file() or path.suffix not in (".cpp", ".h", ".rdef", ""):
            continue
        data = path.read_bytes().replace(b"\r\n", b"\n")
        target = dest / path.name
        if target.is_file() and target.read_bytes() == data:
            continue
        target.write_bytes(data)
        count += 1
    print(f"copied {count} Doubles files")


def patch_jams() -> None:
    line_once(HAIKU / "src" / "apps" / "Jamfile",
        "HaikuSubInclude doubles ;\n", "HaikuSubInclude devices ;\n",
        "doubles jam")
    regular = HAIKU / "build" / "jam" / "images" / "definitions" / "regular"
    line_once(regular, "\tDoubles\n",
        "SYSTEM_APPS += [ FFilterByBuildFeatures\n\tActivityMonitor\n\tAutoRaise\n",
        "Doubles SYSTEM_APPS", end="] ;")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
