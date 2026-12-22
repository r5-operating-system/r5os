#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of CPU Info, Quick Preview and the mount_server.

Chosen by the owner on 22 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 21). CPU Info (C1) and Quick Preview (Q3) had no icon of their own:
a processor lying on the floor, and a window with a yellow tab and a
picture. The mount_server (N2) had a floppy disk and a CD on its drive; now
an NVMe board lies on it. All three are drawn on Haiku's floor axes with
scripts/floor_icon.py.

The mount_server's drive is Haiku's own: the first shapes of Haiku's icon,
read from haiku/src/servers/mount/mount_server.rdef and unchanged.

	python3 scripts/generate-info-icons.py          write the icons
	python3 scripts/generate-info-icons.py --check  fail when one differs
"""
from __future__ import annotations

import importlib.util
import pathlib
import re
import subprocess
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
CPU_INFO = ROOT / "distro/apps/cpuinfo/CPUInfo.rdef"
QUICK_PREVIEW = ROOT / "distro/apps/quickpreview/QuickPreview.rdef"
MOUNT_SERVER = ROOT / "distro/smb/src/servers/mount/mount_server.rdef"
HAIKU_MOUNT_SERVER = "haiku/src/servers/mount/mount_server.rdef"


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


old = _load("old_icons", "generate-old-icons.py")
floor = old.floor
solid, linear, BLACK, SHADOW = floor.solid, floor.linear, floor.BLACK, floor.SHADOW

BOARD = ((80, 190, 110), (36, 130, 70))
BOARD_L, BOARD_R = (16, 90, 46), (12, 70, 36)
GOLD = (232, 186, 64)
LID = ((250, 252, 255), (172, 182, 196))
LID_L, LID_R = (206, 212, 222), (122, 130, 144)
CHIP = ((84, 90, 102), (44, 48, 58))
CHIP_L, CHIP_R = (24, 26, 32), (14, 16, 20)
FRAME = ((240, 242, 246), (214, 218, 226))
FRAME_L, FRAME_R = (222, 226, 232), (150, 156, 168)
TAB = ((255, 232, 120), (255, 214, 50))
TAB_L, TAB_R = (255, 203, 0), (200, 150, 0)
INK = (40, 44, 52)


def _flat(fl, u0, v0, u1, v1, h):
	return fl.face([(u0, v0, h), (u1, v0, h), (u1, v1, h), (u0, v1, h)])


def _line_round(fl, u0, u1, v0, v1, h0, h1, width):
	"""A thinner black line round a box that lies on something."""
	corners = [fl.p(u, v, h) for u in (u0, u1) for v in (v0, v1) for h in (h0, h1)]
	return (floor.grow(floor.hull(corners), width), BLACK)


def _lying_shadow(fl, W, L, height, fill=SHADOW):
	return (fl.cast([(u, v, h) for u in (0, W) for v in (0, L) for h in (0, height)]), fill)


# --- CPU Info -------------------------------------------------------------------

def cpu_info() -> bytes:
	"""A processor: a green board with gold contacts and a metal lid."""
	fl = floor.Floor((33.0, 60.0))
	W, L, T = 33.0, 36.0, 2.6		# the board
	LID_H = 3.2
	near, far = 5.2, 3.0			# the lid's edges, from the board's
	parts = [_lying_shadow(fl, W, L, T + 1)]
	parts += old.box(fl, 0, W, 0, L, 0, T, BOARD, BOARD_L, BOARD_R)
	contacts = 7
	for k in range(contacts):
		u = 1.6 + k * (W - 4.2) / (contacts - 1)
		v = 1.6 + k * (L - 4.2) / (contacts - 1)
		parts.append((_flat(fl, u, 1.0, u + 1.6, 2.8, T), solid(GOLD)))
		parts.append((_flat(fl, 1.0, v, 2.8, v + 1.6, T), solid(GOLD)))
	lid = (near, W - far, near, L - far, T, T + LID_H)
	parts.append(_line_round(fl, *lid, 1.0))
	parts += old.box(fl, *lid, LID, LID_L, LID_R, outline=False)
	return floor.icon(parts)


# --- Quick Preview --------------------------------------------------------------

def quick_preview() -> bytes:
	"""A standing window with a yellow tab, a picture in it."""
	fl = floor.Floor((44.0, 60.5))
	W, H, D = 41.0, 30.5, 3.0
	TAB_H, TAB_W = 6.0, W * 0.55
	BORDER = 2.6
	tab = (W - TAB_W, W, 0, D, H, H + TAB_H)
	window = (0, W, 0, D, 0, H)
	parts = [(fl.cast([(u, v, h) for u in (0, W) for v in (0, D) for h in (0, H)]), SHADOW),
		(fl.box_outline(*tab), BLACK), (fl.box_outline(*window), BLACK)]
	parts += old.box(fl, *tab, TAB, TAB_L, TAB_R, outline=False)
	parts += old.box(fl, *window, FRAME, FRAME_L, FRAME_R, outline=False)

	def to(x, y):
		return fl.p(W - BORDER - (W - 2 * BORDER) * x, 0, H - BORDER - (H - 2 * BORDER) * y)

	edge = 0.02
	parts.append(([to(-edge, -edge), to(1 + edge, -edge), to(1 + edge, 1 + edge),
		to(-edge, 1 + edge)], solid(INK)))
	return floor.icon(parts + old.landscape(to))


# --- mount_server ---------------------------------------------------------------

DRIVE_SHAPES = 10		# of Haiku's icon: the drive; after it the CD and the floppy
ALL_SHAPES = 24			# all shapes of that icon


def haiku_text(path: str) -> str:
	"""A Haiku file; haiku/ may be outside a sparse checkout."""
	return subprocess.run(["git", "-C", str(ROOT), "show", "HEAD:" + path],
		check=True, capture_output=True).stdout.decode("utf-8").replace("\r\n", "\n")


def icon_bytes(text: str) -> bytes:
	block = re.search(r"^resource vector_icon(?: array)? \{(.*?)^\};", text, re.S | re.M)
	if block is None:
		raise SystemExit("no vector_icon")
	return bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]*)"', block.group(1))))


def haiku_drive(haiku_icon: bytes) -> bytes:
	"""Only the drive of Haiku's mount_server icon."""
	return floor.subset(haiku_icon, range(DRIVE_SHAPES), ALL_SHAPES)


def mount_server(haiku_icon: bytes) -> bytes:
	"""Haiku's drive with an NVMe board on it."""
	fl = floor.Floor((23.0, 39.0))		# on top of the drive
	W, L, T = 12.5, 31.0, 1.2
	parts = [_lying_shadow(fl, W, L, T + 3, solid((0, 0, 0), 80)),
		_line_round(fl, 0, W, 0, L, 0, T, 1.6)]
	parts += old.box(fl, 0, W, 0, L, 0, T, BOARD, BOARD_L, BOARD_R, outline=False)
	parts.append((_flat(fl, 0.6, 0, W - 0.6, 2.4, T), solid(GOLD)))
	for v0, v1 in ((4.65, 12.4), (13.95, 18.6), (20.15, 27.9)):
		parts += old.box(fl, 1.6, W - 1.6, v0, v1, T, T + 1.3, CHIP, CHIP_L, CHIP_R, outline=False)
	return floor.icon((), [(haiku_drive(haiku_icon), floor.IDENTITY),
		(floor.icon(parts), floor.IDENTITY)])


# --- writing --------------------------------------------------------------------

def block(data: bytes, holders, comment) -> str:
	return ("// SPDX-SnippetBegin\n"
		+ "".join(f"// SPDX-SnippetCopyrightText: {holder}\n" for holder in holders)
		+ "// SPDX-License-Identifier: MIT\n"
		+ "".join(f"// {line}\n" for line in comment)
		+ "// Written by scripts/generate-info-icons.py; do not edit the bytes by\n// hand.\n"
		+ "resource vector_icon {\n" + floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n")


R5 = "2026 R5 Operating System Contributors"


def with_icon(path: pathlib.Path, icon_block: str) -> str:
	text = path.read_text(encoding="utf-8").replace("\r\n", "\n")
	if "resource vector_icon" in text:
		return floor.replace_icon(text, icon_block, path.name)
	return text.rstrip("\n") + "\n\n" + icon_block


def mount_server_rdef() -> str:
	text = haiku_text(HAIKU_MOUNT_SERVER)
	icon_block = block(mount_server(icon_bytes(text)), (R5, "2009 Haiku, Inc."), (
		"Haiku's drive with R5's NVMe board on it (owner, 22 Dec 2026), in",
		"place of the CD and the floppy disk."))
	text = text.replace("resource vector_icon array {", "resource vector_icon {")
	text = floor.replace_icon(text, icon_block, "mount_server.rdef")
	return _load("screen_icons", "generate-screen-icons.py").HAIKU_HEADER.format(where=HAIKU_MOUNT_SERVER) + text.rstrip("\n") + "\n"


def main() -> int:
	check = "--check" in sys.argv[1:]
	wanted = {
		CPU_INFO: with_icon(CPU_INFO, block(cpu_info(), (R5,),
			("The program icon: a processor (owner, 22 Dec 2026).",))),
		QUICK_PREVIEW: with_icon(QUICK_PREVIEW, block(quick_preview(), (R5,),
			("The program icon: a window with a picture (owner, 22 Dec 2026).",))),
		MOUNT_SERVER: mount_server_rdef(),
	}
	status = 0
	for path, text in wanted.items():
		name = path.relative_to(ROOT).as_posix()
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{name}: " + ("current" if live == text
				else "differs; run scripts/generate-info-icons.py"))
			status |= live != text
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{name}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
