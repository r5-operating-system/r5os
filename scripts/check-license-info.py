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
scripts/check-pr-policy.py runs it on the pull request's HEAD (check
license-info), through find_problems() with git objects instead of files.
"""
from __future__ import annotations

import pathlib
import re
import sys
from typing import Callable

ROOT = pathlib.Path(__file__).resolve().parents[1]
NOTICES = "THIRD_PARTY_NOTICES.md"
LICENSES_TXT = "distro/about/licenses.txt"
TEXTS_TSV = "distro/about/license-texts.tsv"
ABOUT_CPP = "distro/rest/src/apps/aboutsystem/AboutContent.cpp"
HAIKU_LICENSES = "haiku/data/system/data/licenses"

# Read a file of the repository by its path relative to the root; None when
# it is missing.
Reader = Callable[[str], "str | None"]

# Haiku's data/licenses (haiku/data/system/data/licenses). Listed here so
# the check also runs where haiku/ is not checked out.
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
    "FFmpeg (Media Kit)": ["FFmpeg"],
    "vkQuake2": ["vkQuake2"],
    "Servo (libr5servo.so)": ["Servo", "Servo bundled C libraries",
                              "FreeType (bundled in Servo)"],
    "wpa_supplicant": ["wpa_supplicant"],
    "USB audio and MIDI behavior from RenkuOS": ["RenkuOS", "Haiku"],
    "Desktop font and text fixes from RenkuOS": ["RenkuOS", "Haiku"],
    "Web font fixes from RenkuOS": ["RenkuOS", "Haiku"],
    "Text console fix from RenkuOS": ["RenkuOS", "Haiku"],
    "Picture and text request fixes from RenkuOS": ["RenkuOS", "Haiku"],
    "ActivityMonitor temperatures from RenkuOS": ["RenkuOS", "Haiku"],
    "WebPositive fixes from RenkuOS": ["RenkuOS", "Haiku"],
    "Input events for busy programs, from RenkuOS": ["RenkuOS", "Haiku"],
    "Registrar fix from RenkuOS": ["RenkuOS", "Haiku"],
    "USB, input and Bluetooth fixes from air/OS": ["air/OS", "Haiku"],
    "Driver, storage, network and virtio fixes from RenkuOS": ["RenkuOS",
        "Haiku"],
    "Kernel inter-processor message fix from RenkuOS": ["RenkuOS", "Haiku"],
    "exFAT driver": ["RenkuOS", "Date algorithms", "Haiku"],
    "Area split fix from RenkuOS": ["RenkuOS", "Haiku"],
    "NVMM fixes from RenkuOS": ["RenkuOS", "Haiku"],
    "Network stack fixes from open RenkuOS pull requests": ["RenkuOS", "Haiku"],
    "PCI segments": ["Haiku", "R5 Operating System"],
    "PCI bridges the firmware left without bus numbers": [
        "air/OS", "Haiku", "R5 Operating System"],
    "libroot, sound and laptop hardware fixes from air/OS": ["air/OS",
        "Haiku"],
    "Laptop keys and the on-screen level from air/OS": ["air/OS", "Haiku",
        "R5 Operating System"],
    "Security hardening from air/OS": ["air/OS", "Haiku"],
    "Fault signal": ["haiku-pi", "Haiku"],
    "Exited thread stack": ["haiku-pi", "Haiku"],
    "BFS I/O vnode release": ["haiku-pi", "Haiku"],
    "USB controller": ["haiku-pi", "air/OS", "RenkuOS", "Haiku"],
    "USB webcam": ["air/OS", "Haiku"],
    "Touchpads and TrackPoint": ["RenkuOS", "air/OS", "Haiku"],
    "USB disk unplug": ["haiku-pi", "Haiku"],
    "Storage fixes from air/OS": ["air/OS", "Haiku"],
    "packagefs memory, from air/OS": ["air/OS", "Haiku"],
    "VirtIO serial, tunnels, SMBIOS and unix sockets from air/OS": [
        "air/OS", "Haiku"],
    "BFS mount cleanup": ["haiku-pi", "Haiku"],
    "Intel display driver (intel_extreme)": ["RenkuOS", "Haiku"],
    "Profiler timer": ["haiku-pi", "Haiku"],
    "Page writer runs and cached read copy, from air/OS": ["air/OS", "Haiku"],
    "Sleep and wake from air/OS": ["air/OS", "Haiku", "R5 Operating System"],
    "Accelerometer interface from air/OS": ["air/OS", "Haiku"],
    "Time conversion, from air/OS": ["air/OS", "Haiku"],
    "Locks and polling, from air/OS": ["air/OS", "Haiku"],
    "Kernel and VM fixes from air/OS": ["air/OS", "Haiku"],
    "Memory given back, from air/OS": ["air/OS", "Haiku"],
    "Robustness from air/OS": ["air/OS", "Haiku"],
    "NFS server errors, from RenkuOS": ["RenkuOS", "Haiku"],
    "Package updates that fail, from RenkuOS": ["RenkuOS", "Haiku"],
    "Drawing in layers, from RenkuOS": ["RenkuOS", "Haiku"],
    "Damaged data and failed disk requests, from RenkuOS": ["RenkuOS",
        "Haiku"],
    "I/O request iteration": ["haiku-pi", "Haiku"],
    "Fragmented files and the disk, from air/OS": ["air/OS", "Haiku"],
    "BFS indices when a file is removed, from air/OS": ["air/OS", "Haiku"],
    "Page writer flush after a timeout": ["haiku-pi", "Haiku"],
    "Synchronous writes, from air/OS": ["air/OS", "Haiku"],
    "Wired range shrink": ["haiku-pi", "Haiku"],
    "Runtime-loader TLS generation": ["haiku-pi", "Haiku"],
    "Teapot control points": ["Teapot control points"],
    "Jolt Physics (WavePebble 3D)": ["Jolt Physics"],
    "AirPlay receiver": ["AirPlay"],
    "Play on a TV (cast_server)": ["Play on a TV"],
    "SMB client library": ["SMB client library"],
    "SMB file system": ["air/OS", "SMB client library"],
    "CPU topology, scheduler and deep idle": ["air/OS", "Haiku"],
    "Wi-Fi, Bluetooth and the Wi-Fi Kit": ["air/OS", "Haiku"],
    "Network fixes from air/OS": ["air/OS", "Haiku"],
    "Intel Wi-Fi fixes from air/OS and RenkuOS": ["air/OS", "RenkuOS", "Haiku"],
    "TCP and stack fixes from air/OS": ["air/OS", "Haiku"],
    "USB devices from air/OS": ["air/OS", "Haiku"],
    "Touch screens from air/OS, Renku Mobile and RenkuOS": ["air/OS",
        "RenkuOS", "Haiku"],
    "Game controllers": ["Game controllers", "RenkuOS"],
    "Patience card faces": ["Patience card faces"],
    "Device Manager": ["Hardware ID lists", "Haiku"],
    "Power service": ["air/OS", "Haiku"],
    "Skia (in app_server)": ["Skia"],
    "PDFium (in the PDF translator)": ["PDFium", "HarfBuzz"],
    "Realtek card readers (OpenBSD rtsx)": ["Card readers"],
    "NTFS file system (ntfs-3g)": ["NTFS"],
    "GNU coreutils": ["GNU coreutils"],
    "ntfsresize (installer)": ["NTFS"],
    "TimGM6mb (sounds for MIDI music)": ["TimGM6mb"],
    "AMD Display Core (libr5display_amd.so)": ["AMD Display Core"],
    "Intel's graphics driver from Linux (intel_gpu, intel_gpu_screen)": ["Intel graphics driver"],
    "AMD's driver from Linux (amd_gpu)": ["AMD graphics driver"],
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
    "Intel Bluetooth loader and firmware": ["air/OS",
        "Intel Bluetooth firmware"],
    "Realtek RTL8761CU Bluetooth firmware": [
        "Realtek RTL8761CU Bluetooth firmware"],
    "FreeBSD rtlbtfw": ["Realtek Bluetooth loader tables"],
    "FreeBSD amdsmu": ["AMD power controller tables"],
    "AMD CPU microcode": ["AMD CPU microcode"],
    "Intel CPU microcode": ["Intel CPU microcode"],
    "AMD Renoir graphics firmware": ["AMD Renoir graphics firmware"],
    "Firmware for Intel Wi-Fi cards (package)": ["Intel Wi-Fi firmware"],
    "Firmware for graphics cards (packages)": [
        "AMD graphics card firmware", "Intel graphics card firmware"],
    "AMD GFX9 clear-state table": ["AMD graphics clear-state table"],
    "Monocypher": ["Monocypher"],
    "libharu (Save as PDF)": ["libharu"],
    "Epson ESC/P-R (Epson Inkjet printer driver)": [
        "Epson Inkjet printer driver"],
    "PDF Writer (Save as PDF)": ["PDF Writer"],
    "IPP Everywhere (printer fixes and capabilities)": ["IPP Everywhere"],
}

# Sections that do not ship on the image, with the reason.
EXCLUDED = {
    "Interface skill from air/OS":
        "instructions for coding agents in the repository, not in the image",
    "Contributor Covenant": "CODE_OF_CONDUCT.md of the repository; not on "
        "the image.",
    "Mesa packet definitions": "sid.h is read on the build host by "
        "scripts/check-pm4.py; not compiled into the image.",
    "Shader compiler (build tool)": "glslangValidator runs on the build "
        "host; only SPIR-V from R5's own MIT shaders is in the image.",
    "XZ Embedded (R5 Setup for Windows)": "compiled only into R5Setup.exe, "
        "the Windows program; not on the image.",
    "Godot Engine (editor and export templates)": "not on the image; the "
        "godot and godot_templates packages carry Godot's LICENSE.txt and "
        "COPYRIGHT.txt themselves.",
    "List of registers from AMD's umr": "nothing builds it into an image yet",
    "Repairs for Intel's Arc A cards from Linux's i915": "part of the driver "
        "intel_xe, which nothing builds into an image yet",
    "Base of the Linux graphics layer, from air/OS and FreeBSD": "nothing "
        "builds distro/third_party/linux-layer into the image yet; when a "
        "driver does, it needs an entry on the page.",
}


def fail(errors: list[str], message: str) -> None:
    errors.append(message)


def read_file(path: str) -> str | None:
    try:
        return (ROOT / path).read_text(encoding="utf-8")
    except FileNotFoundError:
        return None


def need(read: Reader, path: str) -> str:
    text = read(path)
    if text is None:
        raise SystemExit(f"check-license-info: {path} is missing")
    return text


def notice_sections(read: Reader) -> list[str]:
    return [line[4:].strip()
            for line in need(read, NOTICES).splitlines()
            if line.startswith("### ")]


def page_entries(read: Reader, errors: list[str]) -> dict[str, dict]:
    entries: dict[str, dict] = {}
    order: list[str] = []
    current = None
    for line in need(read, LICENSES_TXT).splitlines():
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


def license_aliases(read: Reader) -> dict[str, str]:
    text = need(read, ABOUT_CPP)
    start = text.find("kLicenseFiles[] = {")
    end = text.find("};", start)
    if start < 0 or end < 0:
        raise SystemExit("kLicenseFiles not found in AboutContent.cpp")
    return dict(re.findall(r'\{ "([^"]+)", "([^"]+)" \}', text[start:end]))


def license_texts(read: Reader, errors: list[str]) -> set[str]:
    names = set()
    for line in need(read, TEXTS_TSV).splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, source = line.split("\t")
        if read(source) is None:
            fail(errors, f"license-texts.tsv: {source} is missing")
        if name in HAIKU_LICENSE_NAMES:
            fail(errors, f"license-texts.tsv: '{name}' would replace "
                 "Haiku's own text")
        names.add(name)
    return names


def find_problems(read: Reader = read_file) -> tuple[list[str], str]:
    """The problems, and a one-line summary when there are none."""
    errors: list[str] = []
    entries = page_entries(read, errors)
    aliases = license_aliases(read)
    shipped = set(HAIKU_LICENSE_NAMES) | license_texts(read, errors)

    for name, entry in entries.items():
        for license in entry["licenses"]:
            file = aliases.get(license, license)
            if file not in shipped:
                fail(errors, f"licenses.txt: '{name}' names licence "
                     f"'{license}', which has no text in data/licenses")
            elif file in HAIKU_LICENSE_NAMES and \
                    read(f"{HAIKU_LICENSES}/MIT") is not None and \
                    read(f"{HAIKU_LICENSES}/{file}") is None:
                # haiku/ is there and no longer has that text.
                fail(errors, f"licenses.txt: '{name}' names licence "
                     f"'{license}', but {HAIKU_LICENSES}/{file} is missing")

    sections = notice_sections(read)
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

    summary = (f"{len(sections)} sections ({len(EXCLUDED)} build-only), "
               f"{len(entries)} entries, every licence has its text")
    return errors, summary


def main() -> int:
    errors, summary = find_problems()
    for error in errors:
        print(f"check-license-info: {error}")
    if errors:
        return 1
    print(f"check-license-info: OK, {summary}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
