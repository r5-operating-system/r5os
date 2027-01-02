#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Problem Reports (docs/design/problem-reports-mockup/README.md). Idempotent
copy of distro/apps/problemreports into the Haiku tree, its Jam SubInclude,
and the regular image's lists. Copy only, no string patch of Haiku C++."""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "apps" / "problemreports"


def copy_sources() -> None:
    dest = HAIKU / "src" / "apps" / "problemreports"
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
    print(f"copied {count} Problem Reports files")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if anchor + line in text:
        print(f"already {path.name} ({tag})")
        return
    if text.count(anchor) != 1:
        raise SystemExit(f"{path}: {anchor.strip()!r} appears "
            f"{text.count(anchor)} times ({tag})")
    path.write_text(text.replace(anchor, anchor + line), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    insert_after(HAIKU / "src" / "apps" / "Jamfile",
        "HaikuSubInclude writan ;\n", "HaikuSubInclude problemreports ;\n",
        "problemreports jam")
    # The list of programs, and the one of the Deskbar menu.
    regular = HAIKU / "build" / "jam" / "images" / "definitions" / "regular"
    insert_after(regular, "\tWritan\n", "\tProblemReports\n",
        "ProblemReports SYSTEM_APPS")
    insert_after(regular, "\tIcon-O-Matic\n", "\tProblemReports\n",
        "ProblemReports in the Deskbar menu")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
