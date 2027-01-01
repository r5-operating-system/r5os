#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""libr5media.so (docs/LIBR5.md, "Media calls"). Idempotent copy of
distro/media/lib into the Haiku tree, its Jam SubInclude and the image
lists. Copy only, no string patch of Haiku C++.

- distro/media/lib -> src/libs/r5media, R5Media.h and CastKit.h in
  headers/os/media, R5CastProtocol.h in headers/private/media:
  libr5media.so, both images

Runs after apply-storage.py, whose lines it follows.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "media" / "lib"


def copy_file(source: pathlib.Path, target: pathlib.Path) -> bool:
    data = source.read_bytes().replace(b"\r\n", b"\n")
    if target.is_file() and target.read_bytes() == data:
        return False
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return True


def copy_sources() -> None:
    count = 0
    library = HAIKU / "src" / "libs" / "r5media"
    for name in ("Jamfile", "R5Media.cpp", "R5Media.h", "CastKit.cpp",
            "CastKit.h", "CastRequest.cpp", "R5CastProtocol.h",
            "libr5media.rdef"):
        if not (SRC / name).is_file():
            raise SystemExit(f"missing {SRC / name}")
        if copy_file(SRC / name, library / name):
            count += 1
    headers = HAIKU / "headers"
    for name, folder in (("R5Media.h", headers / "os" / "media"),
            ("CastKit.h", headers / "os" / "media"),
            ("R5CastProtocol.h", headers / "private" / "media")):
        if copy_file(SRC / name, folder / name):
            count += 1
    print(f"copied {count} r5media files")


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
        "SubInclude HAIKU_TOP src libs r5storage ;\n",
        "SubInclude HAIKU_TOP src libs r5media ;\n", "r5media jam")
    definitions = HAIKU / "build" / "jam" / "images" / "definitions"
    for profile in ("regular", "minimum"):
        insert_after(definitions / profile, "\t\t\tlibr5storage.so\n",
            "\t\t\tlibr5media.so\n", "libr5media.so on " + profile)


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
