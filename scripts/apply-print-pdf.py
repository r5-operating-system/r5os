#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
"""Save as PDF (docs/PRINTERS.md), from distro/print. Idempotent:
- libharu 2.4.6 (distro/print/libharu, Zlib) into src/libs/libharu, with
  its SubInclude;
- PDF Writer on libharu (distro/print/pdfwriter) into
  src/add-ons/print/drivers/pdf_writer, with its SubInclude and its line in
  the regular image's print add-ons;
- the "Save as PDF" printer folder in the regular image, in the place of
  Haiku's Preview printer (owner, 30 Nov 2026: no Preview card; the Preview
  driver stays installed). Login copies the image's printers to
  /boot/system/settings/printers.
Only copies distro/ files and adds Jam SubInclude and image lines."""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
PRINT = ROOT / "distro" / "print"


def copy_tree(source: pathlib.Path, dest: pathlib.Path) -> None:
    if not source.is_dir():
        raise SystemExit(f"missing {source}")
    for path in sorted(source.rglob("*")):
        if not path.is_file():
            continue
        target = dest / path.relative_to(source)
        target.parent.mkdir(parents=True, exist_ok=True)
        data = path.read_bytes()
        if path.suffix in (".c", ".h", ".cpp", ".rdef", "") or path.name == "Jamfile":
            data = data.replace(b"\r\n", b"\n")
        if target.is_file() and target.read_bytes() == data:
            continue
        target.write_bytes(data)
    print(f"copied {source.name} -> {dest}")


def replace_once(path: pathlib.Path, old: str, new: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if new in text:
        if old in text:
            # An older apply added the new line next to the old one.
            path.write_text(text.replace(old, "", 1), encoding="utf-8")
            print(f"patched {path.name} ({tag}, old line removed)")
        else:
            print(f"already {path.name} ({tag})")
        return
    if old not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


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
    copy_tree(PRINT / "libharu", HAIKU / "src" / "libs" / "libharu")
    copy_tree(PRINT / "pdfwriter",
        HAIKU / "src" / "add-ons" / "print" / "drivers" / "pdf_writer")
    rdef = "home-config-settings-printers-save-as-pdf.rdef"
    shutil.copy2(PRINT / "printers" / rdef,
        HAIKU / "src" / "data" / "directory_attrs" / rdef)
    print(f"copied {rdef}")

    insert_once(HAIKU / "src" / "libs" / "Jamfile",
        "SubInclude HAIKU_TOP src libs print ;\n",
        "SubInclude HAIKU_TOP src libs libharu ;\n",
        "libharu SubInclude")
    insert_once(HAIKU / "src" / "add-ons" / "print" / "drivers" / "Jamfile",
        "SubInclude HAIKU_TOP src add-ons print drivers postscript ;\n",
        "SubInclude HAIKU_TOP src add-ons print drivers pdf_writer ;\n",
        "PDF Writer SubInclude")
    regular = HAIKU / "build" / "jam" / "images" / "definitions" / "regular"
    insert_once(regular,
        "\tPS\\ Compatible\n",
        "\tPDF\\ Writer\n",
        "PDF Writer in the image")
    replace_once(regular,
        "AddDirectoryToHaikuImage home config settings printers Preview\n"
        "\t: home-config-settings-printers-preview.rdef ;\n",
        "AddDirectoryToHaikuImage home config settings printers"
        " \"Save as PDF\"\n"
        "\t: home-config-settings-printers-save-as-pdf.rdef ;\n",
        "Save as PDF printer instead of Preview")
    return 0


if __name__ == "__main__":
    sys.exit(main())
