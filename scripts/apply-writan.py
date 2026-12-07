#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""Writan round 1 (docs/WRITAN.md). Idempotent copy of distro/ into the Haiku
tree, the Jam SubIncludes, and the image lists. Copy only, no string patch
of Haiku C++.

- distro/doc               -> src/libs/r5doc, headers in headers/os/document;
                              distro/doc/private in headers/private/document
                              (the equation tree, for Writan and the
                              translators; round 8)
- distro/third_party/*     -> src/libs/{harfbuzz,pugixml,miniz}
- distro/translators/*     -> src/add-ons/translators/{docx,odt,r5document,rtf,stxt}
- distro/apps/writan        -> src/apps/writan
- distro/fonts/noto        -> data/system/data/fonts/ttfonts (Arabic, Hebrew, Math)
- distro/mime_db           -> src/data/mime_db (text/plain, text/rtf and
                              OpenDocument text, with their document icons)
- distro/spelling          -> src/libs/r5spell, R5Spelling.h in
                              headers/os/interface, the dictionaries and
                              hyphenation patterns in data/r5 (round 5)

libr5doc.so and libr5spell.so go in both images (the plain-text translator
of the minimum image links libr5doc.so). Writan and the ODT and DOCX translators go in the regular image only.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
DISTRO = ROOT / "distro"
TEXT = {".c", ".cc", ".cpp", ".h", ".hh", ".hpp", ".rdef", ".md", ".txt", ""}


def copy_file(source: pathlib.Path, target: pathlib.Path) -> bool:
    data = source.read_bytes()
    if source.suffix in TEXT or source.name == "Jamfile":
        data = data.replace(b"\r\n", b"\n")
    if target.is_file() and target.read_bytes() == data:
        return False
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return True


def copy_tree(source: pathlib.Path, target: pathlib.Path,
        suffixes: set[str] | None = None,
        skip: set[str] | None = None) -> int:
    if not source.is_dir():
        raise SystemExit(f"missing {source}")
    count = 0
    for path in sorted(source.rglob("*")):
        if not path.is_file():
            continue
        if skip is not None and path.relative_to(source).parts[0] in skip:
            continue
        if suffixes is not None and path.suffix not in suffixes \
                and path.name not in suffixes:
            continue
        if copy_file(path, target / path.relative_to(source)):
            count += 1
    return count


def copy_sources() -> None:
    count = 0
    doc = DISTRO / "doc"
    count += copy_tree(doc, HAIKU / "src" / "libs" / "r5doc",
        {".cpp", ".h", "Jamfile"})
    # The private headers (the equation tree, round 8) are not public API:
    # headers/private/document, for Writan and the translators.
    count += copy_tree(doc, HAIKU / "headers" / "os" / "document", {".h"},
        {"private"})
    count += copy_tree(doc / "private",
        HAIKU / "headers" / "private" / "document", {".h"})
    for name in ("harfbuzz", "pugixml", "miniz"):
        count += copy_tree(DISTRO / "third_party" / name,
            HAIKU / "src" / "libs" / name)
    for name in ("docx", "odt", "r5document", "rtf", "stxt"):
        count += copy_tree(DISTRO / "translators" / name,
            HAIKU / "src" / "add-ons" / "translators" / name)
    # The R5 RTF Jamfile no longer builds Haiku's convert.cpp, but the file
    # stays in the shared tree: other worktrees build main, and
    # tree-owner.sh does not put deleted files back.
    count += copy_tree(DISTRO / "apps" / "writan",
        HAIKU / "src" / "apps" / "writan")
    count += copy_tree(DISTRO / "mime_db",
        HAIKU / "src" / "data" / "mime_db")
    fonts = HAIKU / "data" / "system" / "data" / "fonts" / "ttfonts"
    for path in sorted((DISTRO / "fonts" / "noto").iterdir()):
        if path.name.startswith(("NotoSansArabic-", "NotoSansHebrew-", "NotoSansMath-",
                "OFL-NotoSans")):
            if copy_file(path, fonts / path.name):
                count += 1
    spelling = DISTRO / "spelling"
    count += copy_tree(spelling, HAIKU / "src" / "libs" / "r5spell",
        {".cpp", ".h", ".rdef", "Jamfile"})
    if copy_file(spelling / "R5Spelling.h",
            HAIKU / "headers" / "os" / "interface" / "R5Spelling.h"):
        count += 1
    for name in ("spelling", "hyphenation"):
        count += copy_tree(spelling / "data" / name,
            HAIKU / "data" / "r5" / name)
    print(f"copied {count} Writan files")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if line in text:
        print(f"already {path.name} ({tag})")
        return
    if anchor not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def patch_jams() -> None:
    libs = HAIKU / "src" / "libs" / "Jamfile"
    for name in ("miniz", "pugixml", "harfbuzz", "r5doc", "r5spell"):
        insert_after(libs, "SubInclude HAIKU_TOP src libs zydis ;\n",
            f"SubInclude HAIKU_TOP src libs {name} ;\n", name)
    insert_after(HAIKU / "src" / "add-ons" / "translators" / "Jamfile",
        "SubInclude HAIKU_TOP src add-ons translators stxt ;\n",
        "SubInclude HAIKU_TOP src add-ons translators odt ;\n", "odt")
    insert_after(HAIKU / "src" / "add-ons" / "translators" / "Jamfile",
        "SubInclude HAIKU_TOP src add-ons translators odt ;\n",
        "SubInclude HAIKU_TOP src add-ons translators docx ;\n", "docx")
    insert_after(HAIKU / "src" / "apps" / "Jamfile",
        "HaikuSubInclude aomi ;\n", "HaikuSubInclude writan ;\n", "writan")

    definitions = HAIKU / "build" / "jam" / "images" / "definitions"
    for profile in ("regular", "minimum"):
        insert_after(definitions / profile, "\t\t\tlibr5icons.so\n",
            "\t\t\tlibr5doc.so\n", "libr5doc.so on " + profile)
        insert_after(definitions / profile, "\t\t\tlibr5doc.so\n",
            "\t\t\tlibr5spell.so\n", "libr5spell.so on " + profile)
    insert_after(definitions / "regular", "\tAomi\n", "\tWritan\n", "Writan")
    insert_after(definitions / "regular", "\tRTFTranslator\n",
        "\tODTTranslator\n", "ODTTranslator")
    insert_after(definitions / "regular", "\tODTTranslator\n",
        "\tDOCXTranslator\n", "DOCXTranslator")


def check_duplicates() -> None:
    checks = [
        (HAIKU / "src" / "libs" / "Jamfile",
            ["SubInclude HAIKU_TOP src libs r5doc ;",
             "SubInclude HAIKU_TOP src libs harfbuzz ;",
             "SubInclude HAIKU_TOP src libs pugixml ;",
             "SubInclude HAIKU_TOP src libs miniz ;",
             "SubInclude HAIKU_TOP src libs r5spell ;"]),
        (HAIKU / "src" / "add-ons" / "translators" / "Jamfile",
            ["SubInclude HAIKU_TOP src add-ons translators odt ;",
             "SubInclude HAIKU_TOP src add-ons translators docx ;"]),
        (HAIKU / "src" / "apps" / "Jamfile", ["HaikuSubInclude writan ;"]),
    ]
    definitions = HAIKU / "build" / "jam" / "images" / "definitions"
    checks.append((definitions / "regular",
        ["\t\t\tlibr5doc.so\n", "\t\t\tlibr5spell.so\n", "\tWritan\n",
         "\tODTTranslator\n", "\tDOCXTranslator\n"]))
    checks.append((definitions / "minimum",
        ["\t\t\tlibr5doc.so\n", "\t\t\tlibr5spell.so\n"]))
    for path, lines in checks:
        text = path.read_text(encoding="utf-8")
        for line in lines:
            if text.count(line) != 1:
                raise SystemExit(f"{path}: {line.strip()!r} appears "
                    f"{text.count(line)} times")
    print("no doubled Writan lines")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    check_duplicates()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
