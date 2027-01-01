#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the icons of five pages of Settings (docs/ICONS.md, "Settings
pages with an icon of their own"; docs/design/ICON-PERSPECTIVE.md, section 36;
owner, 31 Dec 2026): Theme, Fonts, Connections, Discovery and Game controllers.

The A of Fonts is Haiku's, from its FontDemo program. The System category and the
Information page have the icons of Device Manager and CPU Info, copied from those
programs, as the minimum image does not have them.

Writes distro/settings/page_icons.inc.

    python scripts/generate-settings-page-icons.py           write the file
    python scripts/generate-settings-page-icons.py --check   compare, status 1 if it differs
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


packages = _load("package_icons", "generate-package-icons.py")
modern, info, floor = packages.modern, packages.info, packages.floor
_mix, WHITE, BLACK = packages._mix, packages.WHITE, packages.SHADE
solid, linear = floor.solid, floor.linear

OUT = packages.ROOT / "distro/settings/page_icons.inc"
DEVICE_MANAGER = "distro/apps/devicemanager/DeviceManager.rdef"
CPU_INFO = "distro/apps/cpuinfo/CPUInfo.rdef"
FONT_DEMO = "haiku/src/apps/fontdemo/FontDemo.rdef"
LINE = 2.1
ROOM = 62.6				# what an icon may fill of the 64 units

GREEN, RED, BLUE, YELLOW = (70, 190, 90), (235, 70, 65), (60, 140, 245), (255, 200, 40)


# --- Shared -----------------------------------------------------------------------

def fitted(parts) -> bytes:
	"""The parts as an icon, as large as fits, in the middle."""
	xs, ys = [], []
	for points, _, *line in parts:
		reach = line[0] / 2 if line else 0
		xs += [x + s * reach for x, _ in points for s in (-1, 1)]
		ys += [y + s * reach for _, y in points for s in (-1, 1)]
	k = min(ROOM / (max(xs) - min(xs)), ROOM / (max(ys) - min(ys)), 1.15)
	return floor.icon((), [(floor.icon(parts), floor.scaled(round(k, 4),
		round(32 - k * (min(xs) + max(xs)) / 2, 4), round(32 - k * (min(ys) + max(ys)) / 2, 4)))])


def box(fl, bounds, colour):
	return modern.lined_box(fl, bounds, (_mix(colour, WHITE, 0.35), _mix(colour, WHITE, 0.05)),
		_mix(colour, BLACK, 0.12), _mix(colour, BLACK, 0.45), 2.2)


def quad(at, x0, y0, x1, y1, colour):
	return ([at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)], solid(colour))


def round_points(x, y, rx, ry, count=20, start=0, end=360):
	steps = count if end - start == 360 else count + 1
	angles = [math.radians(start + (end - start) * i / count) for i in range(steps)]
	return [(x + rx * math.cos(a), y + ry * math.sin(a)) for a in angles]


def disc(at, x, y, r, colour):
	return ([at(*p) for p in round_points(x, y, r, r)], solid(colour))


def curve(points, closed, steps):
	"""A smooth line through the points (Catmull-Rom)."""
	n, out = len(points), []
	for i in range(n if closed else n - 1):
		near = [points[j % n if closed else min(max(j, 0), n - 1)] for j in range(i - 1, i + 3)]
		a, b, c, d = near
		for s in range(steps):
			t = s / steps
			out.append(tuple(0.5 * (2 * b[k] + (c[k] - a[k]) * t
				+ (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
				+ (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t ** 3) for k in (0, 1)))
	return out if closed else out + [points[-1]]


# --- Theme ------------------------------------------------------------------------

def theme() -> bytes:
	"""A window with a yellow tab, one half light and one half dark."""
	width, height, depth = 40, 34, 4
	fl = floor.Floor((46, 60))
	at = lambda x, y: fl.p(width - x, 0, height - y)
	parts = [(fl.cast(modern.corners((0, width, 0, depth, 0, height))), floor.SHADOW)]
	parts += box(fl, (16, width, 0, depth, height, height + 7), (255, 203, 30))
	parts += box(fl, (0, width, 0, depth, 0, height), (200, 206, 218))
	halves = ((2.5, (250, 251, 253), (150, 160, 178), (40, 120, 235)),
		(20, (38, 43, 56), (130, 142, 166), (255, 140, 40)))
	for x, ground, text, button in halves:
		parts.append(quad(at, x, 2.5, x + 17.5, 31.5, ground))
		parts.append(quad(at, x + 3, 8, x + 14.5, 11, text))
		parts.append(quad(at, x + 3, 14, x + 11.5, 17, text))
		parts.append(quad(at, x + 3, 22, x + 12.5, 27.5, button))
	return fitted(parts)


# --- Fonts ------------------------------------------------------------------------

LETTER_LINE = {1: 5}		# the line of Haiku's A, wide enough at 32 pixels
LETTER_PLACE = floor.scaled(1.0016, -0.8024, -0.0512)


def fonts() -> bytes:
	letter = floor.restroked(info.icon_bytes(info.haiku_text(FONT_DEMO)), LETTER_LINE)
	return floor.icon((), [(letter, LETTER_PLACE)])


# --- Connections ------------------------------------------------------------------

def connections() -> bytes:
	"""A network switch with two cables and their green lights."""
	width, length, height = 44, 20, 13
	fl = floor.Floor((46, 46))
	at = lambda x, y: fl.p(width - x, 0, height - y)
	parts = [(fl.cast(modern.corners((0, width, 0, length, 0, height))), floor.SHADOW)]
	parts += box(fl, (0, width, 0, length, 0, height), (84, 94, 116))
	for port in range(4):
		x = 3 + port * 10.2
		parts.append(quad(at, x, 4.4, x + 7.6, 11.4, (14, 17, 24)))
		parts.append(quad(at, x + 0.4, 1.4, x + 3, 3.2,
			(90, 235, 110) if port > 1 else (60, 68, 86)))
	for x, colour in ((27.2, (45, 130, 240)), (37.4, (255, 185, 30))):
		px, py = at(x, 8.6)
		line = curve([(px, py), (px - 3, py + 5), (px - 4, py + 12), (px - 12, py + 17)], False, 8)
		parts += [(modern._tube(line, 8), floor.BLACK),
			(modern._tube(line, 4), solid(colour))]
	return fitted(parts)


# --- Discovery --------------------------------------------------------------------

def discovery() -> bytes:
	"""A standing radar with the devices it found."""
	size, depth = 44, 6
	middle = size / 2
	fl = floor.Floor((48, 60))
	at = lambda x, y, v=0: fl.p(size - x, v, size - y)
	rim = round_points(middle, middle, middle, middle, 36)
	front, back = [at(*p) for p in rim], [at(*p, depth) for p in rim]
	whole = floor.hull(front + back)
	parts = [(fl.cast([(size - x, v, size - y) for x, y in rim for v in (0, depth)]), floor.SHADOW),
		(floor.grow(whole, LINE), floor.BLACK), (whole, solid((48, 54, 70))),
		(front, linear(front, (168, 173, 185), (96, 106, 128)))]
	parts.append(([at(*p) for p in round_points(middle, middle, 18.6, 18.6, 32)],
		solid((10, 58, 42))))
	parts.append(([at(middle, middle)]
		+ [at(*p) for p in round_points(middle, middle, 18.6, 18.6, 10, -88, -28)],
		solid((70, 225, 120))))
	for r in (12.6, 6.4):
		ring = [at(*p) for p in round_points(middle, middle, r, r, 32)]
		parts.append((ring, solid((48, 140, 92)), 2))
	parts.append((modern._tube([at(middle, middle), at(middle, 3.6)], 2.6),
		solid((190, 255, 205))))
	for x, y, r in ((33, 17, 2.8), (13, 29, 2.8), (14, 14, 2.2)):
		parts.append(disc(at, x, y, r, (255, 225, 70)))
	return fitted(parts)


# --- Game controllers -------------------------------------------------------------

PAD = ((9, 4), (17, 3), (24, 5), (31, 3), (39, 4), (45, 11), (48, 24), (45, 33), (39, 32),
	(33, 24), (24, 23), (15, 24), (9, 32), (3, 33), (0, 24), (3, 11))
PAD_FACE, PAD_SIDE, PAD_DARK = (238, 241, 247), (140, 150, 172), (44, 50, 64)


def strips(top, drop):
	"""The side of a flat thing that is `drop` thick: one piece for each run
	of its edge from the left to the right end, or back."""
	n = len(top)
	left = min(range(n), key=lambda i: top[i][0])
	ring = [top[(left + i) % n] for i in range(n + 1)]
	out, run = [], [ring[0]]
	for a, b in zip(ring, ring[1:]):
		if len(run) > 1 and (b[0] - a[0]) * (run[1][0] - run[0][0]) < 0:
			out.append(run)
			run = [a]
		run.append(b)
	out.append(run)
	return [run + [(x, y + drop) for x, y in reversed(run)] for run in out]


def game_controllers() -> bytes:
	"""A light controller on the floor, its grips to the front."""
	width, length, thick = 48, 35, 6
	fl = floor.Floor((33, 60))
	at = lambda x, y: fl.p(width - x, length - y, thick)
	edge = curve(PAD, True, 5)
	top = [at(*p) for p in edge]
	side = strips(top, thick)
	parts = [(fl.cast([(width - x, length - y, h) for x, y in floor.hull(edge)
		for h in (0, thick)]), floor.SHADOW)]
	parts += [(piece, floor.BLACK, 4) for piece in side + [top]]
	parts += [(piece, solid(PAD_SIDE)) for piece in side]
	parts.append((top, linear(top, _mix(PAD_FACE, WHITE, 0.45), PAD_FACE)))
	parts.append(quad(at, 6.4, 10.2, 15.6, 13.8, PAD_DARK))
	parts.append(quad(at, 9.2, 7.4, 12.8, 16.6, PAD_DARK))
	for x, y, colour in ((37, 7.6, YELLOW), (41.2, 12, RED), (37, 16.4, GREEN), (32.8, 12, BLUE)):
		parts.append(disc(at, x, y, 2.5, colour))
	for x in (17.5, 30.5):
		parts.append(disc(at, x, 19, 4.1, PAD_DARK))
		parts.append(disc(at, x, 18.2, 2.6, _mix(PAD_DARK, WHITE, 0.35)))
	return fitted(parts)


# --- Copies -----------------------------------------------------------------------

def program(rdef) -> bytes:
	return info.icon_bytes((packages.ROOT / rdef).read_text(encoding="utf-8"))


# --- The file ---------------------------------------------------------------------

ICONS = (("kThemeIcon", theme), ("kFontsIcon", fonts), ("kConnectionsIcon", connections),
	("kDiscoveryIcon", discovery), ("kGameControllersIcon", game_controllers),
	("kSystemIcon", lambda: program(DEVICE_MANAGER)),
	("kInformationIcon", lambda: program(CPU_INFO)))
HEAD = """\
// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-FileCopyrightText: Haiku, Inc.
// SPDX-License-Identifier: MIT
// The icons of pages of Settings (owner, 31 Dec 2026; docs/ICONS.md).
// The letter of kFontsIcon is from Haiku's FontDemo. kSystemIcon and
// kInformationIcon are the icons of Device Manager and CPU Info: the
// minimum image does not have those programs.
// Written by scripts/generate-settings-page-icons.py; do not edit the bytes
// by hand.
"""


def text() -> str:
	out = HEAD
	for name, build in ICONS:
		data = build()
		rows = ["\t" + " ".join(f"0x{b:02x}," for b in data[i:i + 12])
			for i in range(0, len(data), 12)]
		out += f"\n\nstatic const uint8 {name}[] = {{\n" + "\n".join(rows) + "\n};\n"
	return out


def main() -> int:
	name = OUT.relative_to(packages.ROOT).as_posix()
	wanted = text()
	if "--check" not in sys.argv[1:]:
		OUT.write_text(wanted, encoding="utf-8", newline="\n")
		print(f"{name}: written")
		return 0
	current = OUT.is_file() and OUT.read_text(encoding="utf-8") == wanted
	print(f"{name}: " + ("current" if current
		else "differs; run scripts/generate-settings-page-icons.py"))
	return 0 if current else 1


if __name__ == "__main__":
	raise SystemExit(main())
