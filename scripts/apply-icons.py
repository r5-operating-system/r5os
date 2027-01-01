#!/usr/bin/env python3
"""Public icon helpers. Idempotent copy into the Haiku tree."""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "icons"
FILES = (
    "Jamfile",
    "R5Icons.cpp",
    "R5Thumbnails.cpp",
    "R5Icons.h",
    "standard_icons.inc",
    "lock_icons.inc",
    "user_folder_icons.inc",
    "TRACKER_ICON_NOTICE.txt",
    "HAIKU_ICON_NOTICE.txt",
)


def replace_once(path: pathlib.Path, old: str, new: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if new in text:
        print(f"already {path.name} ({tag})")
        return
    if old not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def apply_icons(haiku: pathlib.Path | None = None) -> None:
    tree = haiku if haiku is not None else HAIKU
    if not tree.is_dir():
        raise SystemExit(f"haiku tree not found: {tree}")

    dest = tree / "src" / "preferences" / "r5icons"
    dest.mkdir(parents=True, exist_ok=True)
    for name in FILES:
        shutil.copy2(SRC / name, dest / name)
        print(f"copied {name}")

    header = tree / "headers" / "os" / "interface" / "R5Icons.h"
    shutil.copy2(SRC / "R5Icons.h", header)
    print("copied R5Icons.h into the public headers")

    jamfile = tree / "src" / "preferences" / "Jamfile"
    icons_line = "SubInclude HAIKU_TOP src preferences r5icons ;\n"
    jam_text = jamfile.read_text(encoding="utf-8")
    if icons_line in jam_text:
        print(f"already {jamfile.name} (r5icons jam)")
    else:
        replace_once(
            jamfile,
            "SubInclude HAIKU_TOP src preferences settings ;\n",
            icons_line + "SubInclude HAIKU_TOP src preferences settings ;\n",
            "r5icons jam",
        )
    # r5_level_glyph_test (docs/BLUETOOTH.md, step 2): the signal bars draw
    # the same pixels as before they moved into libr5icons.so.
    test_dest = tree / "src" / "bin" / "r5_level_glyph_test"
    test_dest.mkdir(parents=True, exist_ok=True)
    for name in ("Jamfile", "r5_level_glyph_test.cpp"):
        shutil.copy2(SRC / "test" / name, test_dest / name)
    print("copied r5_level_glyph_test")
    bin_jam = tree / "src" / "bin" / "Jamfile"
    test_line = "SubInclude HAIKU_TOP src bin r5_level_glyph_test ;\n"
    if test_line in bin_jam.read_text(encoding="utf-8"):
        print("already src/bin/Jamfile (r5_level_glyph_test)")
    else:
        replace_once(bin_jam, "SubInclude HAIKU_TOP src bin writembr ;\n",
            "SubInclude HAIKU_TOP src bin writembr ;\n" + test_line,
            "r5_level_glyph_test jam")
    regular = tree / "build" / "jam" / "images" / "definitions" / "regular"
    bin_line = "SYSTEM_BIN += r5_level_glyph_test ;\n"
    if bin_line in regular.read_text(encoding="utf-8"):
        print("already regular (r5_level_glyph_test)")
    else:
        replace_once(regular, "SYSTEM_BIN += userguide quicktour welcome ;\n",
            "SYSTEM_BIN += userguide quicktour welcome ;\n" + bin_line,
            "r5_level_glyph_test image")

    # The thumbnail helper Tracker starts when there is work (docs/ICONS.md,
    # "Thumbnails"). In the minimum image, which the regular one includes,
    # as Tracker is in both.
    helper = tree / "src" / "servers" / "r5_thumbnailer"
    helper.mkdir(parents=True, exist_ok=True)
    for name in ("Jamfile", "Thumbnailer.cpp", "Thumbnailer.rdef"):
        shutil.copy2(SRC / "thumbnailer" / name, helper / name)
    print("copied r5_thumbnailer")
    servers_jam = tree / "src" / "servers" / "Jamfile"
    helper_line = "SubInclude HAIKU_TOP src servers r5_thumbnailer ;\n"
    if helper_line in servers_jam.read_text(encoding="utf-8"):
        print("already src/servers/Jamfile (r5_thumbnailer)")
    else:
        replace_once(servers_jam,
            "SubInclude HAIKU_TOP src servers registrar ;\n",
            "SubInclude HAIKU_TOP src servers registrar ;\n" + helper_line,
            "r5_thumbnailer jam")
    minimum = tree / "build" / "jam" / "images" / "definitions" / "minimum"
    if "\tr5_thumbnailer\n" in minimum.read_text(encoding="utf-8"):
        print("already minimum (r5_thumbnailer)")
    else:
        replace_once(minimum, "\tnotification_server\n",
            "\tnotification_server\n\tr5_thumbnailer\n",
            "r5_thumbnailer in SYSTEM_SERVERS")
    # One frame of a video for its thumbnail; regular image, with the other
    # translators.
    frame = tree / "src" / "add-ons" / "translators" / "r5videoframe"
    frame.mkdir(parents=True, exist_ok=True)
    for name in ("Jamfile", "VideoFrameTranslator.cpp",
            "VideoFrameTranslator.rdef"):
        shutil.copy2(SRC / "videoframe" / name, frame / name)
    print("copied r5videoframe")
    translators_jam = tree / "src" / "add-ons" / "translators" / "Jamfile"
    frame_line = "SubInclude HAIKU_TOP src add-ons translators r5videoframe ;\n"
    if frame_line in translators_jam.read_text(encoding="utf-8"):
        print("already translators Jamfile (r5videoframe)")
    else:
        replace_once(translators_jam,
            "SubInclude HAIKU_TOP src add-ons translators webp ;\n",
            "SubInclude HAIKU_TOP src add-ons translators webp ;\n"
            + frame_line, "r5videoframe jam")
    if "\tVideoFrameTranslator\n" in regular.read_text(encoding="utf-8"):
        print("already regular (VideoFrameTranslator)")
    else:
        replace_once(regular, "\tWebPTranslator@libwebp\n",
            "\tWebPTranslator@libwebp\n\tVideoFrameTranslator\n",
            "VideoFrameTranslator image")

    # A page of a PDF, on PDFium (distro/pdfium); regular image, after the
    # video frame translator.
    pdf = tree / "src" / "add-ons" / "translators" / "r5pdf"
    pdf.mkdir(parents=True, exist_ok=True)
    for name in ("Jamfile", "PDFTranslator.cpp", "PDFTranslator.rdef"):
        shutil.copy2(SRC / "pdf" / name, pdf / name)
    print("copied r5pdf")
    pdf_line = "SubInclude HAIKU_TOP src add-ons translators r5pdf ;\n"
    if pdf_line in translators_jam.read_text(encoding="utf-8"):
        print("already translators Jamfile (r5pdf)")
    else:
        replace_once(translators_jam, frame_line, frame_line + pdf_line,
            "r5pdf jam")
    if "\tPDFTranslator\n" in regular.read_text(encoding="utf-8"):
        print("already regular (PDFTranslator)")
    else:
        replace_once(regular, "\tVideoFrameTranslator\n",
            "\tVideoFrameTranslator\n\tPDFTranslator\n",
            "PDFTranslator image")

    lib_line ="\t\t\tlibpackage.so\n"
    lib_insert = "\t\t\tlibpackage.so\n\t\t\tlibr5icons.so\n"
    for profile in ("regular", "minimum"):
        replace_once(
            tree / "build" / "jam" / "images" / "definitions" / profile,
            lib_line,
            lib_insert,
            "libr5icons.so on " + profile,
        )


def main() -> None:
    apply_icons()


if __name__ == "__main__":
    main()
