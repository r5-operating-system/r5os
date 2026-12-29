#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the Settings application icon, the blue gear, into Settings.rdef.

The gear was chosen by the owner on 19 Dec 2026 (docs/ICONS.md, "The
Settings application icon"; the design is in pull request #5707,
docs/design/ICON-PERSPECTIVE.md, section 8): one gear standing upright on
Haiku's floor axes, eight square teeth, R5 blue, a hub with a bore, the
Haiku black outline and a shadow cast on the floor straight to the right.
No wrench.

Everything is plain HVIF: flat and linear-gradient styles, straight-line
paths, path shapes. The outline is a black copy of every part, pushed out
by OUTLINE units and drawn under the gear. The HVIF coordinate and float
writers are the ones of scripts/generate-r5-artwork.py.

	python3 scripts/generate-settings-icon.py          write Settings.rdef
	python3 scripts/generate-settings-icon.py --check  fail when it differs
"""
from __future__ import annotations

import argparse
import importlib.util
import math
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
RDEF = ROOT / "distro" / "settings" / "Settings.rdef"

_spec = importlib.util.spec_from_file_location(
	"r5_artwork", ROOT / "scripts" / "generate-r5-artwork.py")
_artwork = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_artwork)
write_coord = _artwork._write_coord
write_float_24 = _artwork._write_float_24

# The floor axes of the Haiku Icon Guidelines, from the front corner: one
# down per two to the left, one up per one to the right.
LEFT_AXIS = (2 / math.sqrt(5), 1 / math.sqrt(5))
RIGHT_AXIS = (1 / math.sqrt(2), -1 / math.sqrt(2))
LIGHT = (-0.7, -0.7)				# from the upper left

# The gear, in the 64 grid. The design's size B (radius 24.5, centre
# (27, 36)) had its outline half inside the gear; here the whole outline
# lies outside, so the gear is a little smaller to keep the same outer
# size: opaque from (5, 2) to (55, 63), about 2100 pixels at 64.
CENTRE = (27.0, 35.6)
TEETH = 8
R_OUT = 23.3
R_ROOT = R_OUT * 17 / 23
THICK = 8.5 * R_OUT / 23
TOOTH_TOP = 0.45				# share of a tooth at full height
TOOTH_RISE = 0.1				# share of a tooth on each flank
STEPS = 10					# rim points per tooth
HUB = 0.55					# hub ring, share of the root radius
BORE = 0.28					# bore, share of the root radius
OUTLINE = 2.0					# black band outside the gear, units
MITRE = 1.25					# corner reach, times OUTLINE
SHADOW_ALPHA = 104				# Haiku's shadows: 84 to 146
SHADOW_REACH = 0.3				# right shift per unit of height
SHADOW_RISE = 0.14				# the floor's perspective
SHADOW_FLOOR = 63.0

FACE = ((206, 228, 255), (62, 128, 214))	# top, bottom
WALL = ((26, 64, 120), (130, 176, 236))		# dark, light
WALL_LEVELS = 8					# wall colours

STYLE_SOLID = 1
STYLE_GRADIENT = 2
STYLE_SOLID_NO_ALPHA = 3
GRAD_TRANSFORM = 1 << 1
GRAD_NO_ALPHA = 1 << 2
PATH_CLOSED = 1 << 1
PATH_NO_CURVES = 1 << 3
SHAPE_PATH = 10

MARK = "// The application icon is the blue gear."


def profile() -> list[tuple[float, float]]:
	"""The rim in the gear's own plane, centre 0: square teeth."""
	points = []
	start = 0.5 - TOOTH_TOP / 2 - TOOTH_RISE
	for tooth in range(TEETH):
		for k in range(STEPS):
			f = k / STEPS
			a = 2 * math.pi * (tooth + f) / TEETH
			if f < start or f >= 1 - start:
				h = 0.0
			elif f < start + TOOTH_RISE:
				h = (f - start) / TOOTH_RISE
			elif f < 1 - start - TOOTH_RISE:
				h = 1.0
			else:
				h = (1 - start - f) / TOOTH_RISE
			r = R_ROOT + (R_OUT - R_ROOT) * h
			points.append((r * math.cos(a), r * math.sin(a)))
	return points


def circle(r: float, n: int = 40) -> list[tuple[float, float]]:
	return [(r * math.cos(2 * math.pi * i / n), r * math.sin(2 * math.pi * i / n))
		for i in range(n)]


def to_icon(p: tuple[float, float]) -> tuple[float, float]:
	"""The gear stands upright: its x runs along the left floor axis."""
	x, y = p
	return (CENTRE[0] + x * LEFT_AXIS[0], CENTRE[1] + x * LEFT_AXIS[1] - y)


DEPTH = (THICK * RIGHT_AXIS[0], THICK * RIGHT_AXIS[1])


def lightness(normal: tuple[float, float]) -> float:
	"""0 = the dark wall colour, 1 = the light one, by a side's outward
	normal against the light."""
	n = math.hypot(*normal) or 1
	d = -(normal[0] * LIGHT[0] + normal[1] * LIGHT[1]) / n
	t = (1 - d) / 2
	return 1 - (1 - t * t) * 0.9


def mix(a, b, t):
	return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def hull(points):
	points = sorted(set(points))

	def cross(o, a, b):
		return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

	lower, upper = [], []
	for p in points:
		while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
			lower.pop()
		lower.append(p)
	for p in reversed(points):
		while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
			upper.pop()
		upper.append(p)
	return lower[:-1] + upper[:-1]


def grow(points, by):
	"""The polygon pushed out by `by` units: each corner moves along the
	bisector of its two edges' outward normals (mitre, at most MITRE x
	by, so a tooth's corners do not poke out)."""
	count = len(points)
	area = sum(points[i][0] * points[(i + 1) % count][1]
		- points[(i + 1) % count][0] * points[i][1] for i in range(count))
	sign = 1 if area > 0 else -1
	out = []
	for i, (x, y) in enumerate(points):
		normals = []
		for (ax, ay), (bx, by_) in ((points[i - 1], (x, y)), ((x, y), points[(i + 1) % count])):
			ex, ey = bx - ax, by_ - ay
			length = math.hypot(ex, ey) or 1
			normals.append((sign * ey / length, -sign * ex / length))
		mx = normals[0][0] + normals[1][0]
		my = normals[0][1] + normals[1][1]
		length = math.hypot(mx, my)
		if length < 1e-6:
			mx, my, length = normals[1][0], normals[1][1], 1
		mx, my = mx / length, my / length
		cos = max(mx * normals[1][0] + my * normals[1][1], 1 / MITRE)
		out.append((x + mx * by / cos, y + my * by / cos))
	return out


def geometry():
	"""The parts in drawing order: (kind, polygon, fill)."""
	front = [to_icon(p) for p in profile()]
	back = [(x + DEPTH[0], y + DEPTH[1]) for x, y in front]
	parts = []

	# The shadow: the rim, front and back, dropped to the floor and moved
	# right by its height.
	cast = []
	for dx, dy in ((0.0, 0.0), DEPTH):
		for p in circle(R_OUT, 48):
			x, y = to_icon(p)
			x, y = x + dx, y + dy
			h = max(0.0, SHADOW_FLOOR - y)
			cast.append((x + h * SHADOW_REACH, SHADOW_FLOOR - h * SHADOW_RISE))
			if h < 3:
				cast.append((x, y))
	parts.append(("shadow", hull(cast), ("solid", (0, 0, 0, SHADOW_ALPHA))))

	walls = []
	for i in range(len(front)):
		a, b = front[i], front[(i + 1) % len(front)]
		a2, b2 = back[i], back[(i + 1) % len(back)]
		ex, ey = b[0] - a[0], b[1] - a[1]
		normal = (ey, -ex)
		mid = ((a[0] + b[0]) / 2 - CENTRE[0], (a[1] + b[1]) / 2 - CENTRE[1])
		if normal[0] * mid[0] + normal[1] * mid[1] < 0:
			normal = (-normal[0], -normal[1])
		level = round(lightness(normal) * (WALL_LEVELS - 1))
		walls.append(([a, b, b2, a2], level))

	# The outline: every part pushed out, black, under the gear.
	for polygon in [back, front] + [w for w, _ in walls]:
		parts.append(("outline", grow(polygon, OUTLINE), ("solid", (0, 0, 0, 255))))
	for polygon, level in walls:
		colour = mix(WALL[0], WALL[1], level / (WALL_LEVELS - 1))
		parts.append(("wall", polygon, ("solid", colour + (255,))))
	top = min(p[1] for p in front)
	bottom = max(p[1] for p in front)
	parts.append(("face", front, ("linear", top, bottom, FACE[0], FACE[1])))
	ring = [to_icon(p) for p in circle(R_ROOT * HUB)]
	parts.append(("hub", ring, ("linear", bottom, top, FACE[0], FACE[1])))
	bore = [to_icon(p) for p in circle(R_ROOT * BORE)]
	# The bore is a wall facing down and right, away from the light.
	dark = mix(WALL[0], WALL[1], lightness((1.0, 1.0)))
	parts.append(("bore", bore, ("solid", dark + (255,))))
	return parts


def style_bytes(fill) -> bytes:
	if fill[0] == "solid":
		colour = fill[1]
		if colour[3] == 255:
			return bytes([STYLE_SOLID_NO_ALPHA, *colour[:3]])
		return bytes([STYLE_SOLID, *colour])
	_, y0, y1, c0, c1 = fill
	# A linear gradient runs along x from -64 to 64 in its own space; the
	# matrix (sx, shy, shx, sy, tx, ty) turns that into a vertical run from
	# y0 to y1, as in generate-r5-artwork.py.
	step = (y1 - y0) / 128.0
	matrix = (0.0, step, -step, 0.0, 32.0, (y0 + y1) / 2)
	blob = bytes([STYLE_GRADIENT, 0, GRAD_TRANSFORM | GRAD_NO_ALPHA, 2])
	for value in matrix:
		blob += write_float_24(value)
	blob += bytes([0, *c0, 255, *c1])
	return blob


def path_bytes(points) -> bytes:
	blob = bytes([PATH_CLOSED | PATH_NO_CURVES, len(points)])
	for x, y in points:
		blob += write_coord(round(x, 2)) + write_coord(round(y, 2))
	return blob


def icon() -> bytes:
	styles: list[bytes] = []
	paths: list[bytes] = []
	shapes: list[tuple[int, list[int]]] = []
	for kind, polygon, fill in geometry():
		style = style_bytes(fill)
		if style not in styles:
			styles.append(style)
		index = styles.index(style)
		paths.append(path_bytes(polygon))
		# One path per shape: overlapping paths in one shape would cancel
		# each other where they wind opposite ways.
		shapes.append((index, [len(paths) - 1]))
	if max(len(styles), len(paths), len(shapes)) > 255:
		raise SystemExit("more than 255 styles, paths or shapes")
	if any(len(indices) > 255 for _, indices in shapes):
		raise SystemExit("a shape with more than 255 paths")
	blob = bytearray(b"ncif")
	blob.append(len(styles))
	for style in styles:
		blob += style
	blob.append(len(paths))
	for path in paths:
		blob += path
	blob.append(len(shapes))
	for style, indices in shapes:
		blob += bytes([SHAPE_PATH, style, len(indices), *indices, 0])
	return bytes(blob)


def quoted(data: bytes) -> str:
	text = data.hex().upper()
	return "\n".join('\t$"' + text[i:i + 64] + '"' for i in range(0, len(text), 64))


def rdef_with(text: str, data: bytes) -> str:
	block = (
		MARK + "\n"
		"// One gear standing upright on Haiku's floor axes, R5 blue, no wrench\n"
		"// (owner, 19 Dec 2026). Written by scripts/generate-settings-icon.py;\n"
		"// do not edit the bytes by hand.\n"
		'resource(0, "BEOS:ICON") #\'VICN\' array {\n'
		+ quoted(data) + "\n};\n"
	)
	# Drop the old icon and the comment lines right above it.
	text = re.sub(r'(?:^//[^\n]*\n)*^resource\(0, "BEOS:ICON"\).*?^\};\n', "", text,
		count=1, flags=re.S | re.M)
	return text.rstrip() + "\n\n" + block


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--check", action="store_true",
		help="fail when Settings.rdef does not hold this icon")
	parser.add_argument("--hvif", type=pathlib.Path,
		help="also write the HVIF to this file")
	args = parser.parse_args()
	data = icon()
	if args.hvif:
		args.hvif.write_bytes(data)
	text = RDEF.read_text(encoding="utf-8")
	wanted = rdef_with(text, data)
	if args.check:
		if text != wanted:
			sys.exit(f"{RDEF.relative_to(ROOT)}: the Settings icon differs from "
				"scripts/generate-settings-icon.py; run it")
		print(f"Settings icon OK ({len(data)} bytes)")
		return
	RDEF.write_text(wanted, encoding="utf-8", newline="\n")
	print(f"wrote the Settings icon, {len(data)} bytes")


if __name__ == "__main__":
	main()
