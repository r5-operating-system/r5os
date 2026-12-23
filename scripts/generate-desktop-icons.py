#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of Tracker and Deskbar: Haiku's, with R5's windows.

BeOS already had these two pictures: a brown dog that brings a window with a
yellow tab, and a desk with windows and two cubes. Haiku drew them again. R5
keeps the dog, the desk, the cubes and the yellow tabs, and changes the
windows, which had thick gray frames, to the flat ones of R5 (owner, 22 Dec
2026, docs/design/ICON-PERSPECTIVE.md, section 26: T2 and B1). The dog also
has light in its eyes and on its nose. All other shapes are Haiku's,
unchanged.

	python3 scripts/generate-desktop-icons.py          write the icons
	python3 scripts/generate-desktop-icons.py --check  fail when one differs

Each icon is the vector_icon of a copy of the program's Haiku rdef under
distro/rest/src/. The preferences programs of both have the same icon, as in
Haiku.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


keys = _load("key_icons", "generate-key-icons.py")
floor = keys.floor

WHITE = (255, 255, 255)
EDGE = (120, 126, 136)
PAPER = (WHITE, (232, 238, 246))
TAB = ((255, 222, 64), (255, 186, 24))
ORANGE, BLUE, TEXT = (244, 170, 50), (60, 140, 230), (168, 178, 192)
PICTURE = ((150, 206, 255), (40, 128, 226))
SHINE = (150, 150, 158)

# The corners of Haiku's windows, from the upper left, clockwise: body, tab.
# Haiku's black line round each one stays.
DOG_WINDOW = (((6, 29), (29, 38), (29, 56), (6, 45)),
	((6, 25), (16.5, 29), (16.5, 33), (6, 29)))
FRONT_WINDOW = (((2, 18), (26, 25), (26, 50), (2, 40)),
	((2, 14), (12, 16.3), (12, 21), (2, 18)))
BACK_WINDOW = (((6, 10), (30, 17), (30, 42), (6, 32)),
	((6, 6), (16, 8.2), (16, 13), (6, 10)))
EYES = ((8.6, 15.3), (15.6, 17.2))
NOSE = [(8.3, 24), (10.6, 24.6), (10.2, 25.3), (8.5, 24.9)]

# Haiku's shapes: the dog's body and the window's line, the window, the head
TRACKER_SHAPES, DOG_WINDOW_FILLS = 27, range(13, 18)
# The desk, the cubes and the back window's line; its fills; the front
# window's line; its fills
DESKBAR_SHAPES, BACK_FILLS, FRONT_LINE = 45, range(35, 39), 39


def _part(corners, x0, y0, x1, y1):
	"""A piece of a window; x and y run from 0 to 1."""
	def at(x, y):
		return tuple((1 - y) * ((1 - x) * a + x * b) + y * ((1 - x) * d + x * c)
			for a, b, c, d in zip(*corners))

	return [at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)]


def window(place, picture: bool = False) -> bytes:
	"""A window with a yellow tab, a thin edge, and a list or a picture."""
	body, tab = list(place[0]), list(place[1])
	paper = _part(body, 0.045, 0.03, 0.955, 0.965)
	parts = [(body, floor.solid(EDGE)), (paper, floor.linear(paper, *PAPER)),
		(tab, floor.linear(tab, *TAB))]
	if picture:
		parts.append((_part(body, 0.12, 0.12, 0.88, 0.86), floor.linear(body, *PICTURE)))
		return floor.icon(parts)
	for i, colour in enumerate((ORANGE, BLUE, ORANGE)):
		y = 0.16 + i * 0.27
		parts.append((_part(body, 0.14, y, 0.36, y + 0.16), floor.solid(colour)))
		parts.append((_part(body, 0.45, y + 0.04, 0.84, y + 0.11), floor.solid(TEXT)))
	return floor.icon(parts)


def _kept(haiku: bytes, count: int, shapes) -> bytes:
	return floor.restroked(haiku, {}, [i for i in range(count) if i not in shapes])


def _stack(*layers) -> bytes:
	return floor.icon((), [(layer, (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)) for layer in layers])


def tracker_icon(haiku: bytes) -> bytes:
	eyes = [[(x + 0.75 * math.cos(math.pi * i / 6), y + 0.75 * math.sin(math.pi * i / 6))
		for i in range(12)] for x, y in EYES]
	face = floor.icon([(eye, floor.solid(WHITE)) for eye in eyes] + [(NOSE, floor.solid(SHINE))])
	first, last = DOG_WINDOW_FILLS[0], DOG_WINDOW_FILLS[-1]
	return _stack(_kept(haiku, TRACKER_SHAPES, range(first)), window(DOG_WINDOW),
		_kept(haiku, TRACKER_SHAPES, range(last + 1, TRACKER_SHAPES)), face)


def deskbar_icon(haiku: bytes) -> bytes:
	return _stack(_kept(haiku, DESKBAR_SHAPES, range(BACK_FILLS[0])),
		window(BACK_WINDOW, picture=True), _kept(haiku, DESKBAR_SHAPES, [FRONT_LINE]),
		window(FRONT_WINDOW))


TRACKER = "Haiku's Tracker icon with R5's window and light in the eyes"
DESKBAR = "Haiku's Deskbar icon with R5's windows"
ICONS = (
	("haiku/src/apps/tracker/Tracker.rdef", tracker_icon, TRACKER),
	("haiku/src/preferences/tracker/TrackerPreferences.rdef", tracker_icon, TRACKER),
	("haiku/src/apps/deskbar/Deskbar.rdef", deskbar_icon, DESKBAR),
	("haiku/src/preferences/deskbar/DeskbarPreferences.rdef", deskbar_icon, DESKBAR),
)


def main() -> int:
	script = pathlib.Path(__file__).name
	check = "--check" in sys.argv[1:]
	status = 0
	for haiku, make, what in ICONS:
		copy = ROOT / haiku.replace("haiku/src/", "distro/rest/src/", 1)
		data = make(keys.haiku_icon(haiku))
		text = keys.wanted_text(copy, haiku, data, what, script)
		if check:
			live = copy.read_text(encoding="utf-8") if copy.is_file() else ""
			print(f"{copy.name}: " + ("current" if live == text
				else f"differs; run scripts/{script}"))
			status |= live != text
			continue
		copy.parent.mkdir(parents=True, exist_ok=True)
		copy.write_text(text, encoding="utf-8", newline="\n")
		print(f"{copy.name}: {len(data)} bytes")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
