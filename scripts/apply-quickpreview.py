#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Quick Preview (docs/design/TRACKER-2027.md, section 1). Idempotent copy of
distro/apps/quickpreview into the Haiku tree, its Jam SubInclude, and the
regular image's app list. Copy only, no string patch of Haiku C++."""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "apps" / "quickpreview"


def copy_sources() -> None:
    dest = HAIKU / "src" / "apps" / "quickpreview"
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
    print(f"copied {count} Quick Preview files")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if text.count(line) == 1:
        print(f"already {path.name} ({tag})")
        return
    if text.count(line) > 1:
        raise SystemExit(f"{path}: {line.strip()!r} appears {text.count(line)} times")
    if anchor not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    insert_after(HAIKU / "src" / "apps" / "Jamfile",
        "HaikuSubInclude writan ;\n", "HaikuSubInclude quickpreview ;\n",
        "quickpreview jam")
    insert_after(HAIKU / "build" / "jam" / "images" / "definitions" / "regular",
        "\tWritan\n", "\tQuickPreview\n", "QuickPreview SYSTEM_APPS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
