#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the HVIF icon of Doubles.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 13, "D4a bigger"): a 4 tile lying on a 2 tile, the double, on
Haiku's floor axes, in the game's own colours (docs/design/DOUBLES.md,
"Tiles"), the 4 in Manrope Bold (distro/fonts/manrope) printed on its top
along the 45 degree axis. Each tile has the black line; the top tile's
shadow falls on the lower one, and the shadow of both on the floor, straight
to the right. It replaces the four Sudoku cubes of 15 Dec 2026. R5's own
drawing, MIT. Written with scripts/floor_icon.py.

Writes the vector_icon of distro/apps/doubles/Doubles.rdef. --check only
compares and exits 1 when the rdef differs.
"""
from __future__ import annotations

import importlib.util
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
APP_RDEF = ROOT / "distro" / "apps" / "doubles" / "Doubles.rdef"
FONT = ROOT / "distro" / "fonts" / "manrope" / "manrope-bold.ttf"

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

FRONT = (34.0, 60.0)		# the lower tile's front corner; the sketch's
				# (34, 61) moved up one, as the line now lies outside
TILE = 32.0			# the lower tile's sides
HEIGHT = 6.0			# each tile's height
TOP_AT = (3.0, 3.0)		# the top tile's front corner on the lower one
TOP = TILE - 5.0		# the top tile's sides
NUMBER = 0.72			# the number's em, of the tile's side

# (tile colour, number colour), DOUBLES.md
LOWER = ((0xD6, 0xEA, 0xFF), (0x33, 0x41, 0x55))	# the 2
UPPER = ((0x38, 0x98, 0xFF), (0xFF, 0xFF, 0xFF))	# the 4


def shade(rgb, f):
	return tuple(max(0, min(255, int(c * f))) for c in rgb)


def lighter(rgb, t):
	return tuple(int(c + (255 - c) * t) for c in rgb)


def tile(fl, parts, u0, v0, side, h0, colour):
	"""A tile's outline and faces; returns its top."""
	parts.append((fl.box_outline(u0, u0 + side, v0, v0 + side, h0, h0 + HEIGHT), floor.BLACK))
	left, right, top = fl.box(u0, u0 + side, v0, v0 + side, h0, h0 + HEIGHT)
	parts.append((left, floor.solid(shade(colour, 0.82))))
	parts.append((right, floor.solid(shade(colour, 0.62))))
	parts.append((top, floor.linear(top, lighter(colour, 0.35), colour)))
	return top


def number(fl, parts, text, u0, v0, side, h, colour):
	"""`text` on a tile's top, reading along v, its top toward +u, centred
	by its ink as the sketch did."""
	font = floor.Font(FONT)
	scale = NUMBER * side / font.units
	xmin, ymin, xmax, ymax = font.advance_box(text)
	cx, cy = (xmin + xmax) / 2, (ymin + ymax) / 2
	uc, vc = u0 + side / 2, v0 + side / 2
	for contour in font.contours(text):
		if floor.area(contour) > 0:
			raise SystemExit(f"{text}: holes are not drawn")
		parts.append(([fl.p(uc + (y - cy) * scale, vc + (x - cx) * scale, h)
			for x, y in contour], floor.solid(colour)))


def build_icon() -> bytes:
	fl = floor.Floor(FRONT)
	S, H = TILE, HEIGHT
	parts = [(fl.cast([(u, v, 2 * H + 1) for u in (0, S) for v in (0, S)]
		+ [(u, v, 0) for u in (-1.5, S) for v in (-1.5, S + 1.5)]), floor.SHADOW)]
	lower = tile(fl, parts, 0, 0, S, 0, LOWER[0])
	# the lower tile's 2 lies wholly under the top tile, so it is not drawn
	u0, v0 = TOP_AT
	corners = [(u, v) for u in (u0, u0 + TOP) for v in (v0, v0 + TOP)]
	parts.append((floor.clip(fl.cast_on(corners, H, H), lower), floor.SHADOW))
	tile(fl, parts, u0, v0, TOP, H, UPPER[0])
	number(fl, parts, "4", u0, v0, TOP, 2 * H, UPPER[1])
	return floor.icon(parts)


def rdef_block(icon: bytes) -> str:
	return ("// The icon: a 4 tile lying on a 2 tile, on Haiku's floor axes (owner,\n"
		"// 20 Dec 2026). Written by scripts/generate-doubles-icon.py; do not\n"
		"// edit the bytes by hand.\n"
		"resource vector_icon {\n" + floor.quoted(icon) + "\n};\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	icon = build_icon()
	rdef = APP_RDEF.read_text(encoding="utf-8")
	new = floor.replace_icon(rdef, rdef_block(icon), APP_RDEF.name)
	if check:
		if new != rdef:
			print(f"{APP_RDEF.name}: the icon differs; run "
				"scripts/generate-doubles-icon.py")
			return 1
		print(f"{APP_RDEF.name}: the icon is current ({len(icon)} bytes)")
		return 0
	APP_RDEF.write_text(new, encoding="utf-8", newline="\n")
	print(f"{APP_RDEF.name}: {len(icon)} bytes")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
