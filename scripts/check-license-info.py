#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Check that Settings > About R5 > License info lists what R5 ships.

License info is the only third-party notice on the image. It is built from
distro/about/licenses.txt (FillLicenses() in
distro/rest/src/apps/aboutsystem/AboutContent.cpp), followed by Haiku's own
list. This script fails when:

- a "###" section of THIRD_PARTY_NOTICES.md is in neither SECTIONS nor
  EXCLUDED below (a new section needs an entry on the page, or a reason why
  it does not ship);
- an entry named in SECTIONS is not a "# " heading of licenses.txt, or a
  name in SECTIONS or EXCLUDED is no longer a section of the notices;
- an entry has no "License:" or no "Source:" line, or one of its licences
  has no text in /boot/system/data/licenses (Haiku's data/licenses folder
  or distro/about/license-texts.tsv);
- a file of license-texts.tsv is missing;
- the entries are not in order: R5 Operating System, R5 artwork, Haiku,
  then the rest alphabetically.

Run: python3 scripts/check-license-info.py
"""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
NOTICES = ROOT / "THIRD_PARTY_NOTICES.md"
LICENSES_TXT = ROOT / "distro" / "about" / "licenses.txt"
TEXTS_TSV = ROOT / "distro" / "about" / "license-texts.tsv"
ABOUT_CPP = ROOT / "distro" / "rest" / "src" / "apps" / "aboutsystem" / "AboutContent.cpp"
HAIKU_LICENSES = ROOT / "haiku" / "data" / "system" / "data" / "licenses"

# Haiku's data/licenses, for a checkout without the haiku/ tree.
HAIKU_LICENSE_NAMES = {
    "Anti-Grain Geometry", "Apache v2", "Artistic", "Artistic v2.0",
    "BSD (2-clause)", "BSD (3-clause)", "BSD (4-clause)",
    "Be Sample Code License", "Bitstream Charter", "CDDL v1", "CQuantizer",
    "DEC", "GNU GPL font exception", "GNU GPL v1", "GNU GPL v2",
    "GNU GPL v3", "GNU LGPL v2", "GNU LGPL v2.1", "GNU LGPL v3", "ISC",
    "Intel (2xxx firmware)", "Intel (ACPICA)", "LibJPEG", "LibPNG", "MAPM",
    "MIT", "MIT (no promotion)", "MPL v1.1", "MPL v2.0",
    "Marvell (firmware)", "NewOS", "OpenGroup", "Public Domain",
    "SIL Open Font License v1.1", "Zlib",
}

FIXED_FIRST = ["R5 Operating System", "R5 artwork", "Haiku"]

# THIRD_PARTY_NOTICES.md section -> the License info entries that cover it.
SECTIONS = {
    "SDL3 and sdl2-compat": ["SDL3 and sdl2-compat"],
    "libarchive (Archive Kit)": ["libarchive"],
    "vkQuake2": ["vkQuake2"],
    "Servo (libr5servo.so)": ["Servo", "Servo bundled C libraries",
                              "FreeType (bundled in Servo)"],
    "wpa_supplicant": ["wpa_supplicant"],
    "USB audio and MIDI behavior from RenkuOS": ["RenkuOS", "Haiku"],
    "PCI segments": ["Haiku", "R5 Operating System"],
    "Fault signal": ["haiku-pi", "Haiku"],
    "Exited thread stack": ["haiku-pi", "Haiku"],
    "BFS I/O vnode release": ["haiku-pi", "Haiku"],
    "USB controller": ["haiku-pi", "air/OS", "RenkuOS", "Haiku"],
    "USB webcam": ["air/OS", "Haiku"],
    "Touchpads and TrackPoint": ["RenkuOS", "air/OS", "Haiku"],
    "USB disk unplug": ["haiku-pi", "Haiku"],
    "BFS mount cleanup": ["haiku-pi", "Haiku"],
    "Profiler timer": ["haiku-pi", "Haiku"],
    "I/O request iteration": ["haiku-pi", "Haiku"],
    "Page writer flush after a timeout": ["haiku-pi", "Haiku"],
    "Wired range shrink": ["haiku-pi", "Haiku"],
    "Runtime-loader TLS generation": ["haiku-pi", "Haiku"],
    "Teapot control points": ["Teapot control points"],
    "AirPlay receiver": ["AirPlay"],
    "SMB client library": ["SMB client library"],
    "SMB file system": ["air/OS", "SMB client library"],
    "CPU topology, scheduler and deep idle": ["air/OS", "Haiku"],
    "Wi-Fi, Bluetooth and the Wi-Fi Kit": ["air/OS", "Haiku"],
    "Game controllers": ["Game controllers", "RenkuOS"],
    "Device Manager": ["Hardware ID lists", "Haiku"],
    "Power service": ["air/OS", "Haiku"],
    "Skia (in app_server)": ["Skia"],
    "PDFium (in the PDF translator)": ["PDFium", "HarfBuzz"],
    "Realtek card readers (OpenBSD rtsx)": ["Card readers"],
    "NTFS file system (ntfs-3g)": ["NTFS"],
    "ntfsresize (installer)": ["NTFS"],
    "AMD Display Core (libr5display_amd.so)": ["AMD Display Core"],
    "Writan and the Document Kit": ["HarfBuzz", "ICU", "pugixml", "miniz",
                                    "WordCraft", "craft-libs",
                                    "Noto Sans Arabic, Hebrew and Math"],
    "Spelling Kit dictionaries and hyphenation patterns": [
        "English dictionaries", "Dutch dictionary", "French dictionary",
        "Hyphenation patterns"],
    "VirtualBox Guest Additions 7.2.22": ["VirtualBox Guest Additions"],
    "OpenGL stack on the image": ["Mesa", "libglvnd", "LLVM",
                                  "Vulkan loader and tools", "libdrm"],
    "Manrope": ["Manrope"],
    "MediaTek MT7921 firmware": ["MediaTek MT7921 firmware"],
    "Cirrus CS35L41 speaker firmware": ["Cirrus CS35L41 speaker firmware"],
    "Realtek RTL8761CU Bluetooth firmware": [
        "Realtek RTL8761CU Bluetooth firmware"],
    "FreeBSD rtlbtfw": ["Realtek Bluetooth loader tables"],
    "AMD CPU microcode": ["AMD CPU microcode"],
    "Intel CPU microcode": ["Intel CPU microcode"],
    "AMD Renoir graphics firmware": ["AMD Renoir graphics firmware"],
    "AMD GFX9 clear-state table": ["AMD graphics clear-state table"],
    "Monocypher": ["Monocypher"],
    "libharu (Save as PDF)": ["libharu"],
    "Epson ESC/P-R (Epson Inkjet printer driver)": [
        "Epson Inkjet printer driver"],
    "PDF Writer (Save as PDF)": ["PDF Writer"],
}

# Sections that do not ship on the image, with the reason.
EXCLUDED = {
    "Contributor Covenant": "CODE_OF_CONDUCT.md of the repository; not on "
        "the image.",
    "Mesa packet definitions": "sid.h is read on the build host by "
        "scripts/check-pm4.py; not compiled into the image.",
    "Shader compiler (build tool)": "glslangValidator runs on the build "
        "host; only SPIR-V from R5's own MIT shaders is in the image.",
}


def fail(errors: list[str], message: str) -> None:
    errors.append(message)


def notice_sections() -> list[str]:
    return [line[4:].strip()
            for line in NOTICES.read_text(encoding="utf-8").splitlines()
            if line.startswith("### ")]


def page_entries(errors: list[str]) -> dict[str, dict]:
    entries: dict[str, dict] = {}
    order: list[str] = []
    current = None
    for line in LICENSES_TXT.read_text(encoding="utf-8").splitlines():
        line = line.rstrip("\r")
        if line.startswith("# "):
            current = line[2:].strip()
            if current in entries:
                fail(errors, f"licenses.txt: '{current}' twice")
            entries[current] = {"licenses": [], "source": None, "text": False}
            order.append(current)
        elif current is None:
            if line.strip():
                fail(errors, f"licenses.txt: text before the first heading: {line!r}")
        elif line.startswith("License: "):
            entries[current]["licenses"] += [
                name.strip() for name in line[9:].split(", ") if name.strip()]
        elif line.startswith("Source: "):
            entries[current]["source"] = line[8:].strip()
        elif line.startswith("Source code: "):
            pass
        elif line.strip():
            entries[current]["text"] = True

    for name, entry in entries.items():
        if not entry["text"]:
            fail(errors, f"licenses.txt: '{name}' has no description")
        if not entry["licenses"]:
            fail(errors, f"licenses.txt: '{name}' has no License: line")
        if not entry["source"]:
            fail(errors, f"licenses.txt: '{name}' has no Source: line")

    if order[:len(FIXED_FIRST)] != FIXED_FIRST:
        fail(errors, "licenses.txt: the first entries must be "
             + ", ".join(FIXED_FIRST))
    rest = order[len(FIXED_FIRST):]
    if rest != sorted(rest, key=str.casefold):
        fail(errors, "licenses.txt: entries after Haiku are not alphabetical: "
             + ", ".join(rest))
    return entries


def license_aliases() -> dict[str, str]:
    text = ABOUT_CPP.read_text(encoding="utf-8")
    start = text.find("kLicenseFiles[] = {")
    end = text.find("};", start)
    if start < 0 or end < 0:
        raise SystemExit("kLicenseFiles not found in AboutContent.cpp")
    return dict(re.findall(r'\{ "([^"]+)", "([^"]+)" \}', text[start:end]))


def license_texts(errors: list[str]) -> set[str]:
    names = set()
    for line in TEXTS_TSV.read_text(encoding="utf-8").splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, source = line.split("\t")
        if not (ROOT / source).is_file():
            fail(errors, f"license-texts.tsv: {source} is missing")
        if HAIKU_LICENSES.is_dir() and (HAIKU_LICENSES / name).exists() \
                and not (HAIKU_LICENSES / name).is_symlink():
            # A Haiku text of that name; the copy would replace it.
            if name not in names and name in HAIKU_LICENSE_NAMES:
                fail(errors, f"license-texts.tsv: '{name}' would replace "
                     "Haiku's own text")
        names.add(name)
    return names


def main() -> int:
    errors: list[str] = []
    entries = page_entries(errors)
    aliases = license_aliases()
    shipped = set(HAIKU_LICENSE_NAMES) | license_texts(errors)

    for name, entry in entries.items():
        for license in entry["licenses"]:
            file = aliases.get(license, license)
            if file not in shipped:
                fail(errors, f"licenses.txt: '{name}' names licence "
                     f"'{license}', which has no text in data/licenses")

    sections = notice_sections()
    for section in sections:
        if section in EXCLUDED:
            continue
        if section not in SECTIONS:
            fail(errors, f"THIRD_PARTY_NOTICES.md: '### {section}' has no "
                 "entry in License info (add it to licenses.txt and to "
                 "SECTIONS in this script, or to EXCLUDED with the reason)")
            continue
        for entry in SECTIONS[section]:
            if entry not in entries:
                fail(errors, f"'{section}': License info has no entry "
                     f"'{entry}'")
    for section in list(SECTIONS) + list(EXCLUDED):
        if section not in sections:
            fail(errors, f"'{section}' is no longer a section of "
                 "THIRD_PARTY_NOTICES.md; update this script")

    if errors:
        for error in errors:
            print(f"check-license-info: {error}")
        return 1
    print(f"check-license-info: OK, {len(sections)} sections "
          f"({len(EXCLUDED)} build-only), {len(entries)} entries, "
          f"every licence has its text")
    return 0


if __name__ == "__main__":
    sys.exit(main())
