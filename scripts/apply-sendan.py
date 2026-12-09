#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Sendan round 1 (docs/design/MAIL.md). Idempotent copy of distro/apps/sendan
into the Haiku tree, its Jam SubInclude, and the regular image's list of
applications. Copy only, no string patch of Haiku C++.

- distro/apps/sendan -> src/apps/sendan

Runs after apply-r5ui.py (libr5ui) and apply-writan.py, whose lines it
follows. Sendan goes in the regular image only.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SOURCE = ROOT / "distro" / "apps" / "sendan"
TEXT = {".cpp", ".h", ".rdef", ".txt", ""}


def copy_sources() -> None:
    if not SOURCE.is_dir():
        raise SystemExit(f"missing {SOURCE}")
    target = HAIKU / "src" / "apps" / "sendan"
    count = 0
    for path in sorted(SOURCE.iterdir()):
        if not path.is_file():
            continue
        data = path.read_bytes()
        if path.suffix in TEXT:
            data = data.replace(b"\r\n", b"\n")
        destination = target / path.name
        if destination.is_file() and destination.read_bytes() == data:
            continue
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        count += 1
    print(f"copied {count} Sendan files")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if line in text:
        print(f"already {path.name} ({tag})")
        return
    if anchor not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    apps = HAIKU / "src" / "apps" / "Jamfile"
    insert_after(apps, "HaikuSubInclude writan ;\n",
        "HaikuSubInclude sendan ;\n", "sendan")
    regular = HAIKU / "build" / "jam" / "images" / "definitions" / "regular"
    insert_after(regular, "\tWritan\n", "\tSendan\n", "Sendan")
    for path, line in ((apps, "HaikuSubInclude sendan ;\n"),
            (regular, "\tSendan\n")):
        count = path.read_text(encoding="utf-8").count(line)
        if count != 1:
            raise SystemExit(f"{path}: {line.strip()!r} appears {count} times")
    print("no doubled Sendan lines")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
