#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""cast_server, which plays a file on a TV (docs/design/CHROMECAST.md).
Idempotent copy of distro/cast into the Haiku tree, its Jam SubInclude and
the image list. Copy only, no string patch of Haiku C++.

libr5media.so starts the server when somebody plays something on a TV, so
there is no launch job. Runs after apply-airplay.py, whose lines it follows.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "cast"
FILES = (
    "CastFileServer.cpp",
    "CastFileServer.h",
    "CastMessage.cpp",
    "CastMessage.h",
    "CastServer.cpp",
    "CastServer.rdef",
    "CastSession.cpp",
    "CastSession.h",
    "Jamfile",
    "THIRD_PARTY.md",
)


def copy_sources() -> None:
    target = HAIKU / "src" / "servers" / "cast"
    target.mkdir(parents=True, exist_ok=True)
    count = 0
    for name in FILES:
        data = (SRC / name).read_bytes().replace(b"\r\n", b"\n")
        if (target / name).is_file() and (target / name).read_bytes() == data:
            continue
        (target / name).write_bytes(data)
        count += 1
    print(f"copied {count} cast files")


def insert_after(path: pathlib.Path, anchor: str, line: str) -> None:
    text = path.read_text(encoding="utf-8")
    if text.count(line) == 1:
        print(f"already {path.name} (cast)")
        return
    if line in text:
        raise SystemExit(f"{path}: {line.strip()!r} is there more than once")
    if text.count(anchor) != 1:
        raise SystemExit(f"pattern not found once in {path} (cast)")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"patched {path.name} (cast)")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    insert_after(HAIKU / "src" / "servers" / "Jamfile",
        "SubInclude HAIKU_TOP src servers airplay ;\n",
        "SubInclude HAIKU_TOP src servers cast ;\n")
    insert_after(HAIKU / "build" / "jam" / "images" / "definitions" / "regular",
        "SYSTEM_SERVERS += airplay_server ;\n",
        "SYSTEM_SERVERS += cast_server ;\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
