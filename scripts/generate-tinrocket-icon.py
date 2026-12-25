#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the HVIF icon of Tin Rocket.

A toy rocket of tin with red fins and a red nose, standing on Haiku's floor
axes (docs/ICONS.md, "Perspective"; docs/design/TIN-ROCKET.md, "Icon"): the
light from the upper left, the black line round it, and one flat shadow on
the floor to the right. R5's own drawing, MIT; nothing in it comes from the
game whose files Tin Rocket reads. Written with scripts/floor_icon.py.

Writes the vector_icon of distro/apps/tinrocket/TinRocket.rdef. --check
only compares and exits 1 when the rdef differs.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
APP_RDEF = ROOT / "distro" / "apps" / "tinrocket" / "TinRocket.rdef"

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

	# The shadow of a round body on the floor, to the right.
	parts = [(ellipse(MIDDLE + 9.0, GROUND - 4.0, 23.0, 5.0), floor.SHADOW)]

	for polygon in (left_fin, right_fin, body, nose, front_fin):
		parts.append((floor.grow(floor.hull(polygon), floor.OUTLINE), floor.BLACK))
	add(parts, left_fin, RED)
	add(parts, right_fin, RED_DARK)
	add(parts, body, TIN)
	add(parts, round_part(PROFILE, 0.3, 1), TIN_DARK)
	add(parts, nose, RED)
	add(parts, round_part(NOSE, 0.3, 1), RED_DARK)
	parts.append((ellipse(MIDDLE - 0.8, 30.0, 5.4, 5.4), floor.BLACK))
	add(parts, ellipse(MIDDLE - 0.8, 30.0, 3.8, 3.8), GLASS)
	parts.append((floor.grow(front_fin, 1.2), floor.BLACK))
	add(parts, front_fin, RED)
	return parts


def rdef_block(icon: bytes) -> str:
	return ("// The icon: a toy rocket of tin, on Haiku's floor axes. Written by\n"
		"// scripts/generate-tinrocket-icon.py; do not edit the bytes by hand.\n"
		"resource vector_icon {\n" + floor.quoted(icon) + "\n};\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	icon = floor.icon(build_icon_parts())
	rdef = APP_RDEF.read_text(encoding="utf-8")
	new = floor.replace_icon(rdef, rdef_block(icon), APP_RDEF.name)
	if check:
		if new != rdef:
			print(f"{APP_RDEF.name}: the icon differs; run "
				"scripts/generate-tinrocket-icon.py")
			return 1
		print(f"{APP_RDEF.name}: the icon is current ({len(icon)} bytes)")
		return 0
	APP_RDEF.write_text(new, encoding="utf-8", newline="\n")
	print(f"{APP_RDEF.name}: {len(icon)} bytes")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
