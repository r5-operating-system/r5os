#!/usr/bin/env python3
"""Copy About R5 text into the Haiku tree.

The window itself is the native source in distro/rest/src/apps/aboutsystem.
This script only installs the text files and the Jam search paths.
"""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
ABOUT = HAIKU / "src" / "apps" / "aboutsystem"


def copy_texts() -> None:
    ABOUT.mkdir(parents=True, exist_ok=True)
    # The text as scripts/jam-r5-raw.sh writes it (without CR), and only
    # when it differs: the two used to write it differently in a CRLF
    # worktree, so every build saw it changed and remade About (#4968).
    whatsnew = (ROOT / "distro" / "WHATSNEW").read_bytes().replace(b"\r\n", b"\n")
    target = ABOUT / "r5_whatsnew.txt"
    changed = not target.is_file() or target.read_bytes() != whatsnew
    if changed:
        target.write_bytes(whatsnew)
    shutil.copy2(ROOT / "distro" / "about" / "licenses.txt",
                 ABOUT / "r5_licenses.txt")
    symbol = ROOT / "distro" / "artwork" / "r5-symbol.png"
    artwork = HAIKU / "data" / "artwork"
    if symbol.is_file() and artwork.is_dir():
        shutil.copy2(symbol, artwork / "r5-symbol.png")
    rdef = ABOUT / "AboutSystem.rdef"
    if changed and rdef.is_file():
        rdef.touch()
    print(f"copied WHATSNEW -> {ABOUT / 'r5_whatsnew.txt'}")
    print(f"copied licenses -> {ABOUT / 'r5_licenses.txt'}")


def copy_license_texts() -> None:
    """The licence texts License info links to that Haiku's data/licenses
    does not have (distro/about/license-texts.tsv). The haiku package
    installs that folder in /boot/system/data/licenses."""
    dest = HAIKU / "data" / "system" / "data" / "licenses"
    if not dest.is_dir():
        raise SystemExit(f"missing {dest}")
    table = ROOT / "distro" / "about" / "license-texts.tsv"
    count = 0
    for line in table.read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, source = line.split("\t")
        data = (ROOT / source).read_bytes()
        target = dest / name
        if target.is_file() and target.read_bytes() == data:
            continue
        target.write_bytes(data)
        count += 1
    print(f"copied {count} licence texts -> {dest}")


def patch_jam() -> None:
    jam = ABOUT / "Jamfile"
    text = jam.read_text(encoding="utf-8")
    search = (
        "SEARCH on r5_whatsnew.txt = [ FDirName $(HAIKU_TOP) "
        "src apps aboutsystem ] ;\n"
    )
    depend = "Depends AboutSystem : r5_whatsnew.txt ;\n"
    license_search = (
        "SEARCH on r5_licenses.txt = [ FDirName $(HAIKU_TOP) "
        "src apps aboutsystem ] ;\n"
    )
    license_depend = "Depends AboutSystem : r5_licenses.txt ;\n"
    changed = False
    if license_search not in text and depend in text:
        text = text.replace(depend, depend + license_search + license_depend, 1)
        changed = True
        print("patched Jamfile (licenses jam depend)")
    if search not in text and depend in text:
        text = text.replace(depend, search + depend, 1)
        changed = True
        print("patched Jamfile (whatsnew jam search)")
    if "r5_whatsnew.txt" not in text:
        text += (
            "\nSEARCH on r5_whatsnew.txt = [ FDirName $(HAIKU_TOP) "
            "src apps aboutsystem ] ;\n"
            "Depends AboutSystem : r5_whatsnew.txt ;\n"
            "SEARCH on r5_licenses.txt = [ FDirName $(HAIKU_TOP) "
            "src apps aboutsystem ] ;\n"
            "Depends AboutSystem : r5_licenses.txt ;\n"
        )
        changed = True
        print("patched Jamfile (whatsnew jam depend)")
    if changed:
        jam.write_text(text, encoding="utf-8")
    else:
        print("already Jamfile (about text)")
    link = ": [ TargetLibstdc++ ] be translation localestub\n"
    linked = ": [ TargetLibstdc++ ] be translation localestub libr5ui.so\n"
    if "libr5ui.so" in text:
        print("already Jamfile (libr5ui)")
        return
    if link not in text:
        raise SystemExit("AboutSystem link line not found")
    text = text.replace(link, linked, 1)
    jam.write_text(text, encoding="utf-8", newline="\n")
    print("patched Jamfile (libr5ui)")


def main() -> int:
    copy_texts()
    copy_license_texts()
    patch_jam()
    return 0


if __name__ == "__main__":
    sys.exit(main())
