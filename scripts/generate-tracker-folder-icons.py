#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write Tracker's icons of the system folder, Downloads and the boot disk.

Haiku's have its leaf, a floppy disk, and the leaf or a ladybug. Chosen by the
owner on 23 Dec 2026 (docs/design/ICON-PERSPECTIVE.md, section 30):

	Y10  the system folder: Haiku's folder with the pebble of WavePebble 3D
	D2   Downloads: Haiku's folder with a green arrow
	V2   the boot disk: Haiku's drive with that pebble
	V3   a boot disk that is an NVMe drive: R5's NVMe board with that pebble

	python3 scripts/generate-tracker-folder-icons.py          write the icons
	python3 scripts/generate-tracker-folder-icons.py --check  fail when one differs

The pebble is the icon of WavePebble3D.rdef, which generate-r5-artwork.py
writes: its paths and colours are not touched. It is only made smaller, its
line is wider to match at that size, and its shadow on the floor is left out.
The owner put the pebble in these three icons under MIT (23 Dec 2026), because
nearly every program loads libtracker.so; the pebble itself stays
GPL-3.0-or-later (docs/LICENSING.md).
"""
from __future__ import annotations

import importlib.util
import pathlib
import re
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent

_spec = importlib.util.spec_from_file_location("modern_icons", SCRIPTS / "generate-modern-icons.py")
modern = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(modern)
floor = modern.floor

MADE = {"script": pathlib.Path(__file__).name, "day": "23 Dec 2026"}
TRACKER = ROOT / "distro/desktop/src/kits/tracker"
ICONS = TRACKER / "TrackerIcons.rdef"
NVME_BOOT = TRACKER / "r5_nvme_boot_icon.h"
PEBBLE = ROOT / "distro/apps/pebble3d/WavePebble3D.rdef"
OPEN_TRACKER = "1991-2000 Be Incorporated (Open Tracker License)"

FOLDER_SHAPES, HOME_SHAPES = 8, 13	# R_HomeDirIcon: the folder, then the house
PEBBLE_SHAPES, PEBBLE_LINES = 19, 9	# its shadow, 9 black lines, then the pebble
PEBBLE_LINE = 7						# 4 at the size it is drawn here
DRIVE_SHAPES, DRIVE_LIGHTS = 8, 3	# Haiku's drive; its last shapes are the lights
DRIVE_LINE = 8						# the boot disk: 7 is not dark enough there
ON_FOLDER = (0.62, -6.5, 28.8)
ON_DRIVE = (0.56, -5.0, 31.0)
ON_NVME = (0.5, -6.0, 34.5)

GREEN = ((180, 255, 140), (33, 180, 33))
ARROW_AT, ARROW_SIZE, LINE = (15.0, 36.0), 1.25, 4
ARROW = ((-4, 0), (4, 0), (4, 9), (9.5, 9), (0, 19), (-9.5, 9), (-4, 9))


def resource(path: pathlib.Path, head: str) -> bytes:
	"""The icon of the resource that starts with `head` in an rdef."""
	text = path.read_text(encoding="utf-8")
	start = text.index("\n" + head)
	return bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]+)"',
		text[start:text.index("};", start)])))


def header(name: str) -> bytes:
	"""The icon in one of Tracker's own headers."""
	text = (TRACKER / name).read_text(encoding="utf-8")
	return bytes(int(value, 16) for value in re.findall(r"0x([0-9a-f]{2})",
		text[text.index("[] = {"):text.index("};")]))


def folder() -> bytes:
	return floor.subset(resource(ICONS, "resource(R_HomeDirIcon)"),
		range(FOLDER_SHAPES), HOME_SHAPES)


def with_pebble(under: bytes, place, line=PEBBLE_LINE) -> bytes:
	pebble = floor.subset(resource(PEBBLE, "resource vector_icon"),
		range(1, PEBBLE_SHAPES), PEBBLE_SHAPES)
	pebble = floor.restroked(pebble, {i: line for i in range(PEBBLE_LINES)})
	return floor.icon((), [(under, floor.IDENTITY), (pebble, floor.scaled(*place))])


def boot_disk() -> bytes:
	"""Haiku's drive with the pebble where its lights are. They are left out: a
	bit of the green one would show beside the pebble."""
	drive = floor.subset(header("r5_drive_icon.h"), range(DRIVE_SHAPES - DRIVE_LIGHTS),
		DRIVE_SHAPES)
	return with_pebble(drive, ON_DRIVE, DRIVE_LINE)


def downloads() -> bytes:
	x, y = ARROW_AT
	arrow = [(x + a * ARROW_SIZE, y + b * ARROW_SIZE) for a, b in ARROW]
	badge = floor.icon([(arrow, floor.BLACK, LINE), (arrow, floor.linear(arrow, *GREEN))])
	return floor.icon((), [(folder(), floor.IDENTITY), (badge, floor.IDENTITY)])


def nvme_boot_header(data: bytes) -> str:
	rows = "\n".join("\t" + " ".join(f"0x{b:02x}," for b in data[i:i + 12])
		for i in range(0, len(data), 12))
	return f"""/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The boot disk when it is an NVMe drive (docs/ICONS.md, "The system folder,
 * Downloads and the boot disk"): r5_nvme_drive_icon.h with the pebble of
 * WavePebble 3D. Written by scripts/{MADE['script']};
 * do not edit by hand.
 */
#ifndef R5_NVME_BOOT_ICON_H
#define R5_NVME_BOOT_ICON_H


static const uint8 kR5NVMeBootIcon[] = {{
{rows}
}};
static const size_t kR5NVMeBootIconSize = sizeof(kR5NVMeBootIcon);


#endif	// R5_NVME_BOOT_ICON_H
"""


def wanted_files() -> dict:
	text = ICONS.read_text(encoding="utf-8")
	for name, data, holder, what in (
		("R_BeosFolderIcon", with_pebble(folder(), ON_FOLDER), OPEN_TRACKER,
			"The system folder: Haiku's folder with R5's pebble, in place of the leaf"),
		("R_DownloadDirIcon", downloads(), OPEN_TRACKER,
			"Downloads: Haiku's folder with a green arrow, in place of the floppy disk"),
		("R_BootVolumeIcon", boot_disk(), modern.HAIKU,
			"The boot disk: Haiku's drive with R5's pebble, in place of the leaf"),
	):
		text = modern.named_icon(text, f"resource({name}) #'VICN' array {{", data,
			(holder,), what, **MADE)
	return {ICONS: text, NVME_BOOT: nvme_boot_header(
		with_pebble(header("r5_nvme_drive_icon.h"), ON_NVME))}


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for path, text in wanted_files().items():
		name = path.relative_to(ROOT).as_posix()
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{name}: " + ("current" if live == text else f"differs; run scripts/{MADE['script']}"))
			status |= live != text
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{name}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
