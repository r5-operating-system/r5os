#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The Epson Inkjet printer driver (docs/PRINTERS.md), from
distro/print/escpr: Epson's ESC/P-R library (GPL-2.0-or-later,
distro/print/escpr/README.R5.md) and the R5 driver around it. Idempotent:
copies the folder to src/add-ons/print/drivers/epson_inkjet and adds its
SubInclude and its line in the regular image's print add-ons. Only copies
distro/ files and adds Jam lines."""
from __future__ import annotations

import pathlib
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / "distro" / "print" / "escpr"


def copy_tree(source: pathlib.Path, dest: pathlib.Path) -> None:
    if not source.is_dir():
        raise SystemExit(f"missing {source}")
    for path in sorted(source.rglob("*")):
        if not path.is_file():
            continue
        target = dest / path.relative_to(source)
        target.parent.mkdir(parents=True, exist_ok=True)
        data = path.read_bytes()
        if path.suffix in (".c", ".h", ".cpp", ".rdef") or path.name == "Jamfile":
            data = data.replace(b"\r\n", b"\n")
        if target.is_file() and target.read_bytes() == data:
            continue
        target.write_bytes(data)
    print(f"copied {source.name} -> {dest}")


def insert_once(path: pathlib.Path, anchor: str, addition: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if addition in text:
        print(f"already {path.name} ({tag})")
        return
    if anchor not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + addition, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def main() -> int:
    copy_tree(SOURCE,
        HAIKU / "src" / "add-ons" / "print" / "drivers" / "epson_inkjet")
    insert_once(HAIKU / "src" / "add-ons" / "print" / "drivers" / "Jamfile",
        "SubInclude HAIKU_TOP src add-ons print drivers postscript ;\n",
        "SubInclude HAIKU_TOP src add-ons print drivers epson_inkjet ;\n",
        "Epson Inkjet SubInclude")
    insert_once(HAIKU / "build" / "jam" / "images" / "definitions" / "regular",
        "\tPS\ Compatible\n",
        "\tEpson\ Inkjet\n",
        "Epson Inkjet in the image")
    return 0


if __name__ == "__main__":
    sys.exit(main())
