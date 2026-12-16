#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the HVIF icon of Doubles (docs/design/DOUBLES.md, "What is
reused", Icon; preview docs/design/doubles-mockup/icon.html).

The cube is the cube of Haiku's Sudoku icon (haiku/src/apps/sudoku/
Sudoku.rdef: its outline and its three faces with their gradients), MIT,
Copyright 2007-2009 Haiku, Inc. It is read from that file with
`git show HEAD:...` (the haiku/ tree is not on disk in a worktree) and used
four times, in a square of two by two seen from the side, back to front in
sky blue, R5 blue, seafoam and gold (the gold one keeps Sudoku's own
colours). No grid, no shadow; the four cubes fill the icon like a normal
Haiku icon (owner, 15 Dec 2026). The placement is that of icon.html.

Writes the vector_icon of distro/apps/doubles/Doubles.rdef. MIT, like the
Sudoku icon it comes from. Run from the repository root or from scripts/.
--check only compares and exits 1 when the rdef differs.
"""
from __future__ import annotations

import importlib.util
import pathlib
import re
import subprocess
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPTS))

_spec = importlib.util.spec_from_file_location("writan_icons",
	SCRIPTS / "generate-writan-icons.py")
icons = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(icons)

ROOT = SCRIPTS.parent
APP_RDEF = ROOT / "distro" / "apps" / "doubles" / "Doubles.rdef"
SUDOKU_RDEF = "haiku/src/apps/sudoku/Sudoku.rdef"

SHAPE_FLAG_TRANSFORM = 1 << 1

# Sudoku's icon: style 0 is the black of the outline, styles 1 to 3 the
# gradients of the left, top and right face; path 2 is the outline of the
# cube, paths 3 to 5 its faces (the same order as in Sudoku's shapes 9 to
# 13). Checked below against the shapes themselves.
OUTLINE_PATH = 2
FACE_PATHS = (3, 4, 5)
FACE_STYLES = (1, 2, 3)

# Each cube: the centre it is moved to and its colours (left, top and right
# face: two gradient stops each), from icon.html. None keeps Sudoku's own.
CUBES = [
	((38.9, 16.6), [((150, 200, 255), (70, 140, 230)),
		((255, 255, 255), (200, 228, 255)),
		((60, 130, 220), (120, 182, 255))]),          # sky blue
	((50.8, 21.2), [((56, 152, 255), (0, 100, 210)),
		((235, 245, 255), (140, 195, 255)),
		((0, 90, 200), (0, 132, 255))]),              # R5 blue
	((30.0, 22.0), [((120, 205, 165), (60, 150, 110)),
		((235, 255, 245), (170, 225, 195)),
		((55, 140, 100), (101, 184, 145))]),          # seafoam
	((41.9, 26.6), None),                             # gold
]
CUBE_SCALE = 0.6
CUBE_ORIGIN = (30.0, 22.0)
# The outline in pixels of the 64 grid (icon.html: 2.4).
OUTLINE_WIDTH = 2.4
MARGIN = 3.0


def sudoku_icon() -> bytes:
	text = subprocess.run(["git", "show", "HEAD:" + SUDOKU_RDEF], cwd=ROOT,
		check=True, capture_output=True, text=True).stdout
	block = text[text.index("resource vector_icon"):]
	block = block[:block.index("};")]
	return bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]+)"', block)))


def read_float_24(data: bytes) -> float:
	value = (data[0] << 16) | (data[1] << 8) | data[2]
	if value == 0:
		return 0.0
	sign = (value >> 23) & 1
	exponent = ((value >> 17) & 0x3F) - 32
	mantissa = (value & 0x1FFFF) << 6
	bits = (sign << 31) | ((exponent + 127) << 23) | mantissa
	import struct
	return struct.unpack("<f", struct.pack("<I", bits))[0]


def read_coord(data: bytes, i: int) -> tuple:
	if data[i] & 0x80:
		value = ((data[i] & 0x7F) << 8) | data[i + 1]
		return value / 102.0 - 128.0, i + 2
	return data[i] - 32.0, i + 1


def path_polygon(path: bytes) -> list:
	"""The corner points of a path of straight lines (HVIF line or plain
	points; the cube has no curves)."""
	flags, count = path[0], path[1]
	i = 2
	points = []
	if flags & 4:
		raise SystemExit("unexpected command path in the cube")
	per_point = 2 if flags & 8 else 6
	for _ in range(count):
		values = []
		for _ in range(per_point):
			value, i = read_coord(path, i)
			values.append(value)
		points.append((values[0], values[1]))
	return points


def shape_matrix(shape: bytes) -> list:
	paths = shape[2]
	flags = shape[3 + paths]
	if not flags & SHAPE_FLAG_TRANSFORM:
		raise SystemExit("the cube's face has no transformation")
	start = 4 + paths
	return [read_float_24(shape[start + 3 * n:start + 3 * n + 3])
		for n in range(6)]


def apply(matrix: list, point: tuple) -> tuple:
	sx, shy, shx, sy, tx, ty = matrix
	x, y = point
	return (sx * x + shx * y + tx, shy * x + sy * y + ty)


def recolour(style: bytes, stops: list | None) -> bytes:
	"""A gradient style of Sudoku with new colours for its two stops."""
	if stops is None:
		return style
	if style[0] != icons.STYLE_GRADIENT or style[3] != 2:
		raise SystemExit("unexpected style in the cube")
	flags = style[2]
	if not flags & 4 or flags & 16:
		raise SystemExit("the cube's gradient is not plain RGB")
	head = 4 + (18 if flags & 2 else 0)
	data = bytearray(style[:head])
	rest = style[head:]
	for n, colour in enumerate(stops):
		offset = rest[n * 4]
		data += bytes([offset, *colour])
	return bytes(data)


def build_icon() -> bytes:
	styles, paths, shapes = icons.split_hvif(sudoku_icon())

	# The faces of the cube: each takes its style and path, with the same
	# transformation.
	cube_shapes = [s for s in shapes if s[0] == icons.SHAPE_PATH
		and s[2] == 1 and s[3] in FACE_PATHS]
	if [(s[1], s[3]) for s in cube_shapes] != list(zip(FACE_STYLES,
			FACE_PATHS)):
		raise SystemExit("Sudoku's cube is not where it was")
	matrix = shape_matrix(cube_shapes[0])
	outline = path_polygon(paths[OUTLINE_PATH])

	# Where each cube goes, then the four together fitted in the icon.
	def place(centre: tuple) -> list:
		s = CUBE_SCALE
		return [s, 0.0, 0.0, s, centre[0] - s * CUBE_ORIGIN[0],
			centre[1] - s * CUBE_ORIGIN[1]]

	def compose(outer: list, inner: list) -> list:
		a1, b1, c1, d1, e1, f1 = outer
		a2, b2, c2, d2, e2, f2 = inner
		return [a1 * a2 + c1 * b2, b1 * a2 + d1 * b2,
			a1 * c2 + c1 * d2, b1 * c2 + d1 * d2,
			a1 * e2 + c1 * f2 + e1, b1 * e2 + d1 * f2 + f1]

	corners = []
	for centre, _ in CUBES:
		whole = compose(place(centre), matrix)
		corners += [apply(whole, p) for p in outline]
	left = min(x for x, _ in corners)
	right = max(x for x, _ in corners)
	top = min(y for _, y in corners)
	bottom = max(y for _, y in corners)
	k = min((64 - 2 * MARGIN) / (right - left),
		(60 - 2 * MARGIN) / (bottom - top))
	fit = [k, 0.0, 0.0, k, (64 - (right - left) * k) / 2 - left * k,
		MARGIN - top * k]

	# The outline's width is a whole number in the path's own units (the
	# HVIF stroke transformer stores a byte).
	stroke = max(1, round(OUTLINE_WIDTH / (matrix[0] * CUBE_SCALE * k)))

	new_styles = [styles[0]]
	new_paths = [paths[OUTLINE_PATH]] + [paths[p] for p in FACE_PATHS]
	new_shapes = []
	for centre, colours in CUBES:
		whole = compose(fit, compose(place(centre), matrix))
		transform = b"".join(icons.write_float_24(v) for v in whole)
		face_styles = []
		for n, style in enumerate(FACE_STYLES):
			face_styles.append(len(new_styles))
			new_styles.append(recolour(styles[style],
				colours[n] if colours is not None else None))
		new_shapes.append(bytes([icons.SHAPE_PATH, 0, 1, 0,
			SHAPE_FLAG_TRANSFORM | icons.SHAPE_FLAG_TRANSFORMERS])
			+ transform
			+ bytes([1, icons.TRANSFORMER_STROKE, stroke + 128, 0, 4]))
		for n in range(3):
			new_shapes.append(bytes([icons.SHAPE_PATH, face_styles[n], 1,
				n + 1, SHAPE_FLAG_TRANSFORM]) + transform)
	return icons.hvif(new_styles, new_paths, new_shapes)


def rdef_block(icon: bytes) -> str:
	return ("// The icon: the cube of Haiku's Sudoku icon (MIT, Haiku, Inc.)\n"
		"// four times, made by scripts/generate-doubles-icon.py.\n"
		"resource vector_icon {\n" + icons.hvif_hex(icon) + "\n};\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	icon = build_icon()
	rdef = APP_RDEF.read_text(encoding="utf-8")
	new = icons.replace_block(rdef,
		r"(//[^\n]*\n)*resource vector_icon \{.*?\};\n", rdef_block(icon))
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
