#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the HVIF icon of Red Rocks.

A small rocket that stands between two red rocks, on Haiku's floor
axes (docs/ICONS.md, "Perspective"; docs/design/RED-ROCKS.md, "Icon"): the
light from the upper left, the black line round it, and one flat shadow on
the floor to the right. R5's own drawing, MIT; nothing in it comes from the
game whose files Red Rocks reads. Written with scripts/floor_icon.py.

Writes the vector_icon of distro/apps/redrocks/RedRocks.rdef. --check
only compares and exits 1 when the rdef differs.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
APP_RDEF = ROOT / "distro" / "apps" / "redrocks" / "RedRocks.rdef"

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

MIDDLE = 28.0			# the rocket's axis
GROUND = 56.0			# where the front fin stands
BASE = 48.0				# the bottom of the body
SHOULDER = 21.0			# where the nose begins
TIP = 4.0
FLAT = 0.32				# a circle's height on the floor, of its width

# Half the width of the body at a height, from the bottom to the nose.
PROFILE = ((BASE, 7.0), (44.0, 9.0), (38.0, 10.5), (32.0, 10.8), (26.0, 9.8),
	(SHOULDER, 8.0))
NOSE = ((SHOULDER, 8.0), (16.0, 5.8), (10.0, 2.8), (TIP, 0.6))

TIN = ((0xF4, 0xF7, 0xFA), (0xB4, 0xC0, 0xCC))
TIN_DARK = ((0xA6, 0xB2, 0xC0), (0x6E, 0x7A, 0x8A))
RED = ((0xF0, 0x5A, 0x48), (0xC8, 0x2C, 0x24))
RED_DARK = ((0xB4, 0x2A, 0x22), (0x82, 0x16, 0x14))
ROCK_TOP = ((0xF2, 0x8C, 0x62), (0xD8, 0x62, 0x40))
ROCK_LEFT = ((0xD6, 0x5A, 0x3C), (0xA8, 0x3A, 0x28))
ROCK_RIGHT = ((0x9A, 0x34, 0x26), (0x6E, 0x20, 0x1A))
GLASS = ((0x9C, 0xD8, 0xFF), (0x2C, 0x78, 0xC8))


def ellipse(cx, cy, rx, ry, count=20):
	return [(cx + rx * math.cos(2 * math.pi * i / count),
		cy + ry * math.sin(2 * math.pi * i / count)) for i in range(count)]


def round_part(profile, left, right):
	"""The part of a round body between two of its sides, -1 to 1, with the
	curve of the floor at both ends."""
	def rim(y, half):
		return [(MIDDLE + half * (left + (right - left) * i / 6),
			y + half * FLAT * math.sqrt(max(0.0,
				1 - (left + (right - left) * i / 6) ** 2)))
			for i in range(7)]

	bottom, top = profile[0], profile[-1]
	return (rim(*bottom) + [(MIDDLE + half * right, y) for y, half in profile[1:-1]]
		+ rim(*top)[::-1]
		+ [(MIDDLE + half * left, y) for y, half in profile[1:-1]][::-1])


def add(parts, polygon, colours):
	parts.append((polygon, floor.linear(polygon, *colours)))


def build_icon_parts():
	left_fin = [(MIDDLE - 9.5, 34.0), (MIDDLE - 18.0, 44.0), (MIDDLE - 18.5, 53.0),
		(MIDDLE - 7.0, 47.5)]
	right_fin = [(MIDDLE + 9.5, 34.0), (MIDDLE + 18.0, 44.0), (MIDDLE + 18.5, 53.0),
		(MIDDLE + 7.0, 47.5)]
	front_fin = [(MIDDLE - 1.6, 37.0), (MIDDLE + 1.6, 37.0), (MIDDLE + 2.4, GROUND),
		(MIDDLE - 2.4, GROUND)]
	body = round_part(PROFILE, -1, 1)
	nose = round_part(NOSE, -1, 1)

	# The shadow of the rocks on the floor, to the right.
	parts = [([(12.0, 58.0), (40.0, 60.0), (61.0, 56.0), (61.5, 51.0),
		(40.0, 48.0)], floor.SHADOW)]

	for polygon in (left_fin, right_fin, body, nose, front_fin):
		parts.append((floor.grow(floor.hull(small(polygon)), floor.OUTLINE),
			floor.BLACK))
	add(parts, small(left_fin), RED)
	add(parts, small(right_fin), RED_DARK)
	add(parts, small(body), TIN)
	add(parts, small(round_part(PROFILE, 0.3, 1)), TIN_DARK)
	add(parts, small(nose), RED)
	add(parts, small(round_part(NOSE, 0.3, 1)), RED_DARK)
	parts.append((small(ellipse(MIDDLE - 0.8, 30.0, 6.2, 6.2)), floor.BLACK))
	add(parts, small(ellipse(MIDDLE - 0.8, 30.0, 4.0, 4.0)), GLASS)
	parts.append((floor.grow(small(front_fin), 1.2), floor.BLACK))
	add(parts, small(front_fin), RED)

	rock(parts, [(37.0, 57.0), (38.5, 40.0), (44.0, 33.0), (52.0, 34.5),
		(56.0, 41.0), (58.0, 53.0), (48.0, 58.0)], (46.5, 41.5), 2, 4)
	rock(parts, [(4.0, 54.0), (6.0, 45.0), (11.0, 41.0), (19.0, 42.0),
		(22.5, 47.0), (25.5, 57.0), (15.0, 60.0)], (14.0, 47.5), 2, 4)
	return parts


def small(polygon):
	"""A part of the rocket, smaller and behind the rocks."""
	return [(x * 0.8 + 6.0, y * 0.8 + 1.5) for x, y in polygon]


def rock(parts, edge, ridge, top_from, top_to):
	"""A rock: its edge from the lower left round to the front corner, and
	the point where its three faces meet."""
	parts.append((floor.grow(floor.hull(edge), floor.OUTLINE), floor.BLACK))
	add(parts, edge[:top_from] + [ridge, edge[-1]], ROCK_LEFT)
	add(parts, [ridge] + edge[top_to:], ROCK_RIGHT)
	add(parts, edge[top_from - 1:top_to + 1] + [ridge], ROCK_TOP)


def rdef_block(icon: bytes) -> str:
	return ("// The icon: a rocket between red rocks, on Haiku's floor axes. Written by\n"
		"// scripts/generate-redrocks-icon.py; do not edit the bytes by hand.\n"
		"resource vector_icon {\n" + floor.quoted(icon) + "\n};\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	icon = floor.icon(build_icon_parts())
	rdef = APP_RDEF.read_text(encoding="utf-8")
	new = floor.replace_icon(rdef, rdef_block(icon), APP_RDEF.name)
	if check:
		if new != rdef:
			print(f"{APP_RDEF.name}: the icon differs; run "
				"scripts/generate-redrocks-icon.py")
			return 1
		print(f"{APP_RDEF.name}: the icon is current ({len(icon)} bytes)")
		return 0
	APP_RDEF.write_text(new, encoding="utf-8", newline="\n")
	print(f"{APP_RDEF.name}: {len(icon)} bytes")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
