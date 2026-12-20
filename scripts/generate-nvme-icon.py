#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the NVMe drive icon into the NVMe disk driver.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 15, "N5 without the label"): an M.2 drive lying on Haiku's floor
axes, a green board with its gold contacts and key notch in front and the
screw notch at the far end, under an aluminium heat spreader with fins; the black line round it and its shadow on the floor.
The board is wider and shorter than a real 2280 drive, so it holds at 16
and 32 px.

Before, an NVMe drive showed Haiku's hard disk icon (the kDriveIcon of
the disk drivers). Other drives keep it.

	python3 scripts/generate-nvme-icon.py          write the icon
	python3 scripts/generate-nvme-icon.py --check  fail when it differs

It writes kDriveIcon in
distro/kernel/src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp, in an
MIT snippet. The driver hands it out for B_GET_VECTOR_ICON.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
DRIVER = ROOT / "distro/kernel/src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp"
# Tracker's copy: disk nodes are 0600 root (docs/MULTIUSER.md), so Tracker,
# running as the session's account, cannot open the device to ask the
# driver; it draws this copy for a volume on /dev/disk/nvme/.
TRACKER = ROOT / "distro/desktop/src/kits/tracker/r5_nvme_drive_icon.h"

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

FRONT = (24.0, 59.0)		# the board's front corner; one higher than the sketch,
				# as the grown outline reaches one unit further
W, L, T = 20.0, 44.0, 2.4	# the board: across, along, thick
H = 3.2				# the heat spreader's height over the board
INNER_LINE = 1.0		# the line round the heat spreader, on the board

PCB = ((60, 150, 90), (24, 96, 54))
PCB_SIDE = (16, 70, 38)
GOLD = (222, 176, 60)
ALU = ((236, 240, 246), (150, 160, 174))
ALU_LEFT = (200, 206, 216)
ALU_RIGHT = (118, 126, 140)
FIN = (130, 140, 156)

MARK = "// The NVMe drive icon"
SNIPPET = (
	"// SPDX-SnippetBegin\n"
	"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
	"// SPDX-License-Identifier: MIT\n"
	f"{MARK} (owner, 20 Dec 2026): an M.2 drive under a heat\n"
	"// spreader, in place of Haiku's hard disk.\n"
	"// Written by scripts/generate-nvme-icon.py; do not edit the bytes by\n"
	"// hand.\n"
)


def build_icon() -> bytes:
	fl = floor.Floor(FRONT)
	parts = [(fl.cast([(u, v, T + 1.5) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + 1.5)]), floor.SHADOW)]

	# the board
	parts.append((fl.box_outline(0, W, 0, L, 0, T), floor.BLACK))
	left, right, top = fl.box(0, W, 0, L, 0, T)
	parts += [(left, floor.solid(PCB_SIDE)), (right, floor.solid(PCB_SIDE)),
		(top, floor.linear(top, PCB[0], PCB[1]))]

	def flat(u0, v0, u1, v1, h):
		return fl.face([(u0, v0, h), (u1, v0, h), (u1, v1, h), (u0, v1, h)])

	notch = W * 0.28
	for k in range(int(W / 1.3)):
		u = 0.6 + k * 1.3
		if notch - 0.8 < u < notch + 1.0:
			continue
		parts.append((flat(u, 0.2, u + 0.75, 4, T), floor.solid(GOLD)))
	parts.append((flat(notch - 0.6, 0, notch + 0.8, 3.2, T), floor.solid(PCB_SIDE)))
	screw = [fl.p(W / 2 + 2.2 * math.cos(t), L - 2.2 * math.sin(t), T)
		for t in (math.pi * i / 12 for i in range(13))]
	parts.append((screw, floor.solid(PCB_SIDE)))

	# the heat spreader
	u0, u1, v0, v1 = 0.8, W - 0.8, 6.0, L - 4
	corners = [fl.p(u, v, h) for u in (u0, u1) for v in (v0, v1) for h in (T, T + H)]
	parts.append((floor.grow(floor.hull(corners), INNER_LINE), floor.BLACK))
	left, right, top = fl.box(u0, u1, v0, v1, T, T + H)
	parts += [(left, floor.solid(ALU_LEFT)), (right, floor.solid(ALU_RIGHT)),
		(top, floor.linear(top, ALU[0], ALU[1]))]
	for k in range(1, 5):
		u = u0 + k * (u1 - u0) / 5
		parts.append((flat(u - 0.35, 7, u + 0.35, L - 5, T + H), floor.solid(FIN)))
	return floor.icon(parts)


def array(data: bytes) -> str:
	rows = []
	for i in range(0, len(data), 12):
		rows.append("\t" + " ".join(f"0x{b:02x}," for b in data[i:i + 12]))
	rows[-1] = rows[-1].rstrip(",")
	return "static const uint8 kDriveIcon[] = {\n" + "\n".join(rows) + "\n};\n"


def driver_with(text: str, data: bytes) -> str:
	block = SNIPPET + array(data) + "// SPDX-SnippetEnd\n"
	if MARK in text:
		at = text.index(MARK)
		start = text.rindex("// SPDX-SnippetBegin\n", 0, at)
		end = text.index("// SPDX-SnippetEnd\n", at) + len("// SPDX-SnippetEnd\n")
	else:
		start = text.index("static const uint8 kDriveIcon[] = {")
		end = text.index("};\n", start) + 3
	return text[:start] + block + text[end:]


def tracker_header(data: bytes) -> str:
	return ("/*\n"
		" * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors\n"
		" * SPDX-License-Identifier: MIT\n"
		" *\n"
		" * The NVMe drive icon for Tracker (docs/ICONS.md, \"The NVMe drive icon\"),\n"
		" * the same bytes as kDriveIcon of the nvme_disk driver. Disk nodes are\n"
		" * 0600 root, so Tracker cannot ask the driver as the session's account.\n"
		" * Written by scripts/generate-nvme-icon.py; do not edit by hand.\n"
		" */\n"
		"#ifndef R5_NVME_DRIVE_ICON_H\n"
		"#define R5_NVME_DRIVE_ICON_H\n\n\n"
		+ array(data).replace("kDriveIcon", "kR5NVMeDriveIcon")
		+ "static const size_t kR5NVMeDriveIconSize = sizeof(kR5NVMeDriveIcon);\n\n\n"
		"#endif	// R5_NVME_DRIVE_ICON_H\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	data = build_icon()
	wanted = {DRIVER: driver_with(DRIVER.read_text(encoding="utf-8"), data),
		TRACKER: tracker_header(data)}
	status = 0
	for path, text in wanted.items():
		if check:
			live = path.read_text(encoding="utf-8") if path.is_file() else ""
			if live != text:
				print(f"{path.name}: the icon differs; run scripts/generate-nvme-icon.py")
				status = 1
			else:
				print(f"{path.name}: the icon is current ({len(data)} bytes)")
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{path.name}: {len(data)} bytes")
	return status

if __name__ == "__main__":
	raise SystemExit(main())
