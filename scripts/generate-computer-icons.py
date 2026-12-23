#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the icons of Backgrounds, the video file, power_daemon,
VirtualMemory, Input, DeviceManager and Time (docs/ICONS.md, "Backgrounds,
video, power, memory, Input, Device Manager and Time").

Chosen by the owner, 23 Dec 2026 (docs/design/ICON-PERSPECTIVE.md, section 33):

	A3  Backgrounds: a painted landscape with Haiku's brush
	B3  the video file: a clapperboard, also on the Videos folder
	    (scripts/generate-user-folder-icons.py)
	C2  power_daemon: the server of the print_server with a bolt
	D1  VirtualMemory: a memory module
	E1  Input: a keyboard with Haiku's mouse
	F2  DeviceManager: a mainboard
	G3  Time: a calendar with a clock

    python scripts/generate-computer-icons.py           write the files
    python scripts/generate-computer-icons.py --check   compare, status 1 if one differs
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import re
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


packages = _load("package_icons", "generate-package-icons.py")
documents = _load("document_icons", "generate-writan-icons.py")
modern, info, floor = packages.modern, packages.info, packages.floor
old, corners, _mix = modern.old, modern.corners, packages._mix
solid, linear, IDENTITY = floor.solid, floor.linear, floor.IDENTITY
WHITE, SHADE = packages.WHITE, packages.SHADE

HAIKU_BACKGROUNDS = "haiku/src/preferences/backgrounds/Backgrounds.rdef"
HAIKU_INPUT = "haiku/src/preferences/input/Input.rdef"
BOARD_GREEN, GOLD = (46, 150, 84), (236, 190, 64)
YELLOW, STRIPE, SCREEN = (255, 190, 40), (28, 32, 40), (58, 64, 78)


def _box(fl, box, colour, line=2.2):
	"""A box in shades of one colour."""
	return modern.lined_box(fl, box, (_mix(colour, WHITE, 0.35), _mix(colour, WHITE, 0.05)),
		_mix(colour, SHADE, 0.12), _mix(colour, SHADE, 0.45), line)


def _shadow(fl, *box):
	return (fl.cast(corners(box)), floor.SHADOW)


# --- Backgrounds ------------------------------------------------------------------

BRUSH, BACKGROUNDS_SHAPES = range(1, 9), 18		# in Haiku's icon; after it the roll


def backgrounds() -> bytes:
	fl = floor.Floor((46, 60))
	W, D, H, EDGE = 40, 3, 34, 2
	parts = [_shadow(fl, 0, W, 0, D, 0, H)] + _box(fl, (0, W, 0, D, 0, H), (236, 240, 246))
	parts += old.landscape(lambda x, y:
		fl.p(W - EDGE - (W - 2 * EDGE) * x, 0, H - EDGE - (H - 2 * EDGE) * y))
	# the brush is made smaller and its line with it, so its line is wider
	brush = floor.restroked(floor.subset(modern.haiku_icon(HAIKU_BACKGROUNDS), BRUSH,
		BACKGROUNDS_SHAPES), {0: 6})
	return floor.icon((), [(floor.icon(parts), floor.scaled(1.0, 4.9, -2.1)),
		(brush, floor.scaled(0.72, 1.2, 24.6))])


# --- The video file ---------------------------------------------------------------

def _stripes(at, width, height):
	"""Five slanted white stripes; at(u, h) places a point of the bar."""
	parts, count, slant = [], 5, 1.5
	for i in range(count):
		a = width * i / count
		b = a + width / count / 2
		parts.append(([at(min(a + slant, width), 0), at(min(b + slant, width), 0),
			at(max(b - 1, 0), height), at(max(a - 1, 0), height)], solid(WHITE)))
	return parts


def clapperboard() -> bytes:
	fl = floor.Floor((46, 59))
	W, D, H, BAR = 40, 3, 24, 6
	board = (0, W, 0, D, 0, H)
	parts = [_shadow(fl, *board[:5], H + 8)] + _box(fl, board, SCREEN)
	parts.append((fl.face([(W, 0, H), (0, 0, H), (0, 0, H - BAR), (W, 0, H - BAR)]),
		solid(STRIPE)))
	parts += _stripes(lambda u, h: fl.p(u, 0, H - BAR + h), W, BAR)
	turn = math.radians(17)		# the arm is open, its hinge at the left

	def arm(u, h, v=0):
		return fl.p(W - (W - u) * math.cos(turn), v, H + 1.4 + (W - u) * math.sin(turn) + h)

	whole = floor.hull([arm(u, h, v) for u in (0, W) for h in (0, BAR) for v in (0, D)])
	parts += [(floor.grow(whole, 2.2), floor.BLACK), (whole, solid((84, 92, 108))),
		([arm(W, BAR), arm(0, BAR), arm(0, 0), arm(W, 0)], solid(STRIPE))]
	parts += _stripes(arm, W, BAR)
	parts.append(([fl.p(W * (1 - x), 0, (H - BAR) * (1 - y))
		for x, y in ((0.376, 0.2), (0.665, 0.5), (0.376, 0.8))], solid(YELLOW)))
	return floor.icon((), [(floor.icon(parts), floor.scaled(1.109, -4.45, -5.1))])


# --- power_daemon -----------------------------------------------------------------

BOLT = ((14, 30), (3, 30), (9, 19.5), (2, 19.5), (18, 0), (13.5, 14), (21, 14))


def power_daemon() -> bytes:
	fl = floor.Floor((40, 60))
	W, L, LAYER, STEP = 34, 22, 6.4, 7.6
	bottoms = [k * STEP for k in range(3)]
	parts = [_shadow(fl, 0, W, 0, L, 0, 20)]
	for z in bottoms:
		parts += _box(fl, (0, W, 0, L, z, z + LAYER), (70, 78, 94))
	for z in bottoms:
		parts.append((fl.face([(29, 0, z + 2), (26.5, 0, z + 2), (26.5, 0, z + 4.4),
			(29, 0, z + 4.4)]), solid((90, 230, 110))))
	# the bolt: its front, its back and the sides between them
	fl, depth, line = floor.Floor((45, 53)), 4.5, 4
	front, back = (([fl.p(u, v, h) for u, h in BOLT]) for v in (0, depth))
	count = len(BOLT)
	sides = [back] + [[front[i], front[(i + 1) % count], back[(i + 1) % count], back[i]]
		for i in range(count)]
	parts += [(face, floor.BLACK, line) for face in sides + [front]]
	parts += [(face, solid((190, 110, 0))) for face in sides]
	parts.append((front, linear(front, (255, 219, 126), (255, 190, 20))))
	return floor.icon((), [(floor.icon(parts), floor.scaled(1.084, -5.38, -4.67))])


# --- VirtualMemory ----------------------------------------------------------------

def virtual_memory() -> bytes:
	fl = floor.Floor((42, 58))
	W, L, T, CHIPS, CONTACTS, NOTCH = 46, 17, 2.4, 4, 9, 5
	parts = [_shadow(fl, 0, W, 0, L, 0, 4)] + _box(fl, (0, W, 0, L, 0, T), BOARD_GREEN)
	step = (W - 2) / CONTACTS
	for i in range(CONTACTS):
		if i != NOTCH:
			u = 1.2 + i * step
			parts.append((info._flat(fl, u, 0, u + step * 0.62, 2.8, T), solid(GOLD)))
	step = (W - 3) / CHIPS
	for i in range(CHIPS):
		u = 1.8 + i * step
		chip = (u, u + step * 0.78, 5, L - 2.5, T, T + 1.8)
		parts.append(info._line_round(fl, *chip, 0.9))
		parts += old.box(fl, *chip, info.CHIP, info.CHIP_L, info.CHIP_R, outline=False)
	return floor.icon((), [(floor.icon(parts), floor.scaled(1.088, 2.16, -12.05))])


# --- Input ------------------------------------------------------------------------

def _keyboard() -> bytes:
	fl = floor.Floor((36, 36))
	W, L, T, ROWS, KEYS = 38, 17, 3, 3, 7
	SPACE = (2, 4)		# the space bar takes these keys of the nearest row
	parts = [_shadow(fl, 0, W, 0, L, 0, T)] + _box(fl, (0, W, 0, L, 0, T), (74, 82, 98), 2.4)
	width, depth, near = (W - 2) / KEYS, (L - 2) / ROWS, 1.4
	for row in range(ROWS):
		for key in range(KEYS):
			last = key
			if row == 0 and SPACE[0] <= key <= SPACE[1]:
				if key != SPACE[0]:
					continue
				last = SPACE[1]
			parts.append((info._flat(fl, near + key * width, near + row * depth,
				near + (last + 0.76) * width, near + (row + 0.72) * depth, T),
				solid((240, 244, 250))))
	return floor.icon(parts)


def input_icon() -> bytes:
	text = info.haiku_text(HAIKU_INPUT)
	# the program's icon comes first, then the pictures of its pages
	block = text[text.index('"mouse_icon"'):]
	mouse = bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]+)"', block[:block.index("};")])))
	mouse = floor.restroked(mouse, {1: 7, 2: 7})	# made smaller, as the brush
	return floor.icon((), [(_keyboard(), floor.scaled(1.064, 0.9, 1.87)),
		(mouse, floor.scaled(0.66, 21.4, 22.4))])


# --- DeviceManager ----------------------------------------------------------------

def device_manager() -> bytes:
	fl = floor.Floor((34, 59))
	W, L, T = 38, 38, 2
	parts = [_shadow(fl, 0, W, 0, L, 0, T + 2)] + _box(fl, (0, W, 0, L, 0, T), BOARD_GREEN, 2.4)
	for box, colour in (
			((21, 34, 21, 34, T, T + 3.4), (206, 212, 222)),	# the processor
			((3, 6, 17, 35, T, T + 4.4), (50, 110, 215)),		# memory
			((8.5, 11.5, 17, 35, T, T + 4.4), (50, 110, 215)),
			((5, 33, 4, 6.6, T, T + 3), (60, 66, 80)),			# slots
			((5, 33, 10, 12.6, T, T + 3), (60, 66, 80))):
		parts.append(info._line_round(fl, *box, 1.1))
		parts += old.box(fl, *box, (_mix(colour, WHITE, 0.4), colour),
			_mix(colour, SHADE, 0.15), _mix(colour, SHADE, 0.45), outline=False)
	return floor.icon((), [(floor.icon(parts), floor.scaled(0.955, 2.95, -2.4))])


# --- Time -------------------------------------------------------------------------

DAY, DAY_HEIGHT, DAY_WIDTH, DAY_LINE = "27", 0.44, 0.623, 5


def _calendar() -> bytes:
	fl = floor.Floor((40, 52))
	W, D, H, BAND = 36, 5, 38, 0.27
	parts = [_shadow(fl, 0, W, 0, D, 0, H)] + _box(fl, (0, W, 0, D, 0, H), (246, 248, 252))

	def at(x, y):
		return fl.p(W - W * x, 0, H - H * y)

	band = [at(0, 0), at(1, 0), at(1, BAND), at(0, BAND)]
	_, right, top = fl.box(0, W, 0, D, H * (1 - BAND), H)
	parts += [(band, linear(band, (250, 90, 80), (214, 40, 44))),
		(right, solid((150, 20, 28))), (top, solid((255, 130, 118)))]
	for x in (0.25, 0.75):
		ring = [at(x, -0.1), at(x, 0.13)]
		parts += [(modern._tube(ring, 4.6), floor.BLACK),
			(modern._tube(ring, 2), solid((220, 226, 236)))]
	unit = DAY_HEIGHT / 7
	strokes = [documents.path_bytes([sum((at(0.5 + p[i] * unit * DAY_WIDTH,
		0.63 + (p[i + 1] - 3.5) * unit) for i in (0, 2, 4)), ()) for p in stroke], False)
		for stroke in documents.label_strokes(DAY, 0, 0)]
	number = documents.hvif([documents.solid(50, 58, 74)], strokes,
		[documents.shape(0, list(range(len(strokes))), (0.0, 4.0), stroke=DAY_LINE)])
	return floor.icon(parts, [(number, IDENTITY)])


def _clock() -> bytes:
	fl = floor.Floor((58, 58))
	middle, radius, depth = (14, 13), 11, 3
	rim, inner = ([(middle[0] + x, middle[1] + y) for x, y in old.circle(0, 0, r, 36)]
		for r in (radius, 8.4))
	front, back = ([fl.p(u, v, h) for u, h in rim] for v in (0, depth))
	whole = floor.hull(front + back)
	parts = [(floor.grow(whole, 2.2), floor.BLACK), (whole, solid((20, 120, 124))),
		(front, linear(front, (168, 228, 228), (96, 206, 206))),
		([fl.p(u, 0, h) for u, h in inner], solid(WHITE))]
	for end in ((14, 19), (9.6, 13)):
		parts.append((modern._tube([fl.p(middle[0], 0, middle[1]), fl.p(end[0], 0, end[1])], 2),
			floor.BLACK))
	return floor.icon(parts)


def time_icon() -> bytes:
	place = floor.scaled(0.994, -0.3, 8.96)
	return floor.icon((), [(_calendar(), place), (_clock(), place)])


# --- writing ----------------------------------------------------------------------

SCRIPT = "generate-computer-icons.py"
VIDEO = "video.super"
# the icon, its rdef, Haiku's rdef when R5's is a copy, whether shapes of
# Haiku's are in it, what it is
ICONS = (
	(backgrounds, "distro/desktop/src/preferences/backgrounds/Backgrounds.rdef",
		HAIKU_BACKGROUNDS, True, "A painted landscape with Haiku's brush"),
	(power_daemon, "distro/power/server/power_daemon.rdef", None, False,
		"A server with a bolt, in place of the lamp"),
	(virtual_memory, "distro/rest/src/preferences/virtualmemory/VirtualMemory.rdef",
		"haiku/src/preferences/virtualmemory/VirtualMemory.rdef", False, "A memory module"),
	(input_icon, "distro/desktop/src/preferences/input/Input.rdef", HAIKU_INPUT, True,
		"A keyboard with Haiku's mouse"),
	(device_manager, "distro/apps/devicemanager/DeviceManager.rdef", None, False, "A mainboard"),
	(time_icon, "distro/rest/src/preferences/time/Time.rdef",
		"haiku/src/preferences/time/Time.rdef", False, "A calendar with a clock"),
)


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for make, file, haiku, haiku_shapes, what in ICONS:
		path = ROOT / file
		if haiku is None and not path.is_file():
			raise SystemExit(f"{file} is missing")
		text = modern.wanted_text(path, haiku, make(), (modern.HAIKU,) if haiku_shapes else (),
			what, script=SCRIPT, day="23 Dec 2026")
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{file}: " + ("current" if live == text else f"differs; run scripts/{SCRIPT}"))
			status |= live != text
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{file}: written")
	return status | packages.write_types(((VIDEO, clapperboard(), "A clapperboard", False),),
		SCRIPT)


if __name__ == "__main__":
	raise SystemExit(main())
