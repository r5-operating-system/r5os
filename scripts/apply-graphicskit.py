#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""libr5graphics.so, the Graphics Kit (docs/LIBR5.md, "Graphics Kit").
Idempotent copy of distro/graphics/lib into the Haiku tree, its Jam
SubInclude and the image lists. Copy only, no string patch of Haiku C++.

- distro/graphics/lib (Jamfile, sources, headers) -> src/libs/r5graphics
- the headers in HEADERS -> headers/os/interface
- libr5graphics.so: both images

Runs after apply-r5media.py, whose lines it follows.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "graphics" / "lib"
HEADERS = ("GPUDevice.h", "VulkanView.h", "VideoPicture.h", "VideoView.h",
    "GraphicsKit.h")
SOURCES = ("Jamfile", "GPUDevice.cpp", "SharedDevice.cpp", "SharedDevice.h",
    "VideoPicture.cpp", "VideoPicturePrivate.h", "VideoView.cpp",
    "VulkanView.cpp", "video_spv.h") + HEADERS


def copy_file(source: pathlib.Path, target: pathlib.Path) -> bool:
    data = source.read_bytes().replace(b"\r\n", b"\n")
    if target.is_file() and target.read_bytes() == data:
        return False
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return True


def copy_sources() -> None:
    count = 0
    library = HAIKU / "src" / "libs" / "r5graphics"
    for name in SOURCES:
        if not (SRC / name).is_file():
            raise SystemExit(f"missing {SRC / name}")
        if copy_file(SRC / name, library / name):
            count += 1
    for name in HEADERS:
        if copy_file(SRC / name,
                HAIKU / "headers" / "os" / "interface" / name):
            count += 1
    print(f"copied {count} r5graphics files")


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
        "SubInclude HAIKU_TOP src libs r5media ;\n",
        "SubInclude HAIKU_TOP src libs r5graphics ;\n", "r5graphics jam")
    definitions = HAIKU / "build" / "jam" / "images" / "definitions"
    for profile in ("regular", "minimum"):
        insert_after(definitions / profile, "\t\t\tlibr5media.so\n",
            "\t\t\tlibr5graphics.so\n", "libr5graphics.so on " + profile)


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
