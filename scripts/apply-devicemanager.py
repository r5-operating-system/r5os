#!/usr/bin/env python3
"""Device Manager (MIT). Idempotent copy into the Haiku tree, Jam SubInclude,
and the regular image app and Deskbar lists."""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "apps" / "devicemanager"


def replace_once(path: pathlib.Path, old: str, new: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if new in text:
        print(f"already {path.name} ({tag})")
        return
    if old not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def line_once(path: pathlib.Path, line: str, anchor: str, tag: str,
        end: str | None = None) -> None:
    """`line` once in the part of the file from `anchor` to `end` (the
    whole rest of the file when `end` is None), added after `anchor`.
    CPU Info and Device Manager both go after the same anchor, so checking
    for anchor plus line added the line again on every apply; extra copies
    in that part are removed."""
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
    dest = HAIKU / "src" / "apps" / "devicemanager"
    dest.mkdir(parents=True, exist_ok=True)
    count = 0
    for path in sorted(SRC.iterdir()):
        if not path.is_file():
            continue
        data = path.read_bytes().replace(b"\r\n", b"\n")
        target = dest / path.name
        if target.is_file() and target.read_bytes() == data:
            continue
        target.write_bytes(data)
        count += 1
    print(f"copied {count} Device Manager files")


def patch_jams() -> None:
    line_once(HAIKU / "src" / "apps" / "Jamfile",
        "HaikuSubInclude devicemanager ;\n", "HaikuSubInclude devices ;\n",
        "devicemanager jam")
    regular = HAIKU / "build" / "jam" / "images" / "definitions" / "regular"
    line_once(regular, "\tDeviceManager\n",
        "SYSTEM_APPS += [ FFilterByBuildFeatures\n\tActivityMonitor\n\tAutoRaise\n",
        "DeviceManager SYSTEM_APPS", end="] ;")
    replace_once(
        regular,
        "DESKBAR_APPLICATIONS +=\n\tActivityMonitor\n",
        "DESKBAR_APPLICATIONS +=\n\tActivityMonitor\n\tDeviceManager\n",
        "DeviceManager Deskbar",
    )


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
