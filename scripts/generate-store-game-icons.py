#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the HVIF icons of five games for R5's store.

Snake, Rockfall, Nonogram, Flood and Untangle (distro/ports/games): each is a
board on Haiku's floor axes, as the tiles of Doubles, with a piece of its game
on it in the game's own colors. Peggy and HexVexed keep their own icons.
R5's own drawing, MIT. Written with scripts/floor_icon.py.

Writes the vector_icon of distro/ports/games/<game>/<Game>.rdef. --check only
compares and exits 1 when one differs.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
GAMES = SCRIPTS.parent / "distro" / "ports" / "games"

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

FRONT = (32.5, 58.0)		# the board's front corner
SIDE = 33.0
HEIGHT = 6.0
EDGE = 2.3					# from the board's side to what lies on it

NIGHT = (0x2C, 0x3A, 0x54)
RED = (0xE5, 0x48, 0x4D)
YELLOW = (0xFF, 0xC2, 0x1A)
GREEN = (0x46, 0xA7, 0x58)
BLUE = (0x00, 0x84, 0xFF)
PURPLE = (0xA4, 0x5F, 0xE0)
ORANGE = (0xFF, 0x8A, 0x3D)
GOLD = (0xFF, 0xB8, 0x00)
SEAFOAM = (0x65, 0xB8, 0x91)
SKY = (0x38, 0x98, 0xFF)
FREE = (0x7D, 0xD3, 0xA8)
WHITE = (0xFF, 0xFF, 0xFF)


def shade(rgb, f):
	return tuple(max(0, min(255, int(c * f))) for c in rgb)


def lighter(rgb, t):
	return tuple(int(c + (255 - c) * t) for c in rgb)


class Board:
	"""A board with its shadow. Places on it are x (to the right) and y (away
	from the viewer), 0 to 1."""

	def __init__(self):
		self.floor = floor.Floor(FRONT)
		fl, s, h = self.floor, SIDE, HEIGHT
		self.parts = [(fl.cast([(u, v, h) for u in (0, s) for v in (0, s)]), floor.SHADOW),
			(fl.box_outline(0, s, 0, s, 0, h), floor.BLACK)]
		left, right, top = fl.box(0, s, 0, s, 0, h)
		self.parts.append((left, floor.solid(shade(NIGHT, 0.85))))
		self.parts.append((right, floor.solid(shade(NIGHT, 0.6))))
		self.parts.append((top, floor.linear(top, lighter(NIGHT, 0.22), NIGHT)))

	def at(self, x, y, h=0.0):
		room = SIDE - 2 * EDGE
		return self.floor.p(EDGE + y * room, EDGE + x * room, HEIGHT + h)

	def add(self, points, color, light=0.3):
		self.parts.append((points, floor.linear(points, lighter(color, light), color)))

	def square(self, x0, y0, x1, y1, color):
		self.add([self.at(x0, y0), self.at(x1, y0), self.at(x1, y1), self.at(x0, y1)], color)

	def disc(self, x, y, r, color, count=14):
		self.add([self.at(x + r * math.cos(2 * math.pi * i / count),
			y + r * math.sin(2 * math.pi * i / count)) for i in range(count)], color, 0.45)

	def line(self, points, width, color):
		"""A line with square ends that lies on the board."""
		for (x0, y0), (x1, y1) in zip(points, points[1:]):
			length = math.hypot(x1 - x0, y1 - y0)
			dx, dy = (x1 - x0) / length * width / 2, (y1 - y0) / length * width / 2
			polygon = [self.at(x0 - dy, y0 + dx), self.at(x1 - dy, y1 + dx),
				self.at(x1 + dy, y1 - dx), self.at(x0 + dy, y0 - dx)]
			self.parts.append((polygon, floor.solid(color)))


def squares(board, rows, colors):
	count = len(rows)
	gap = 0.045
	for row, line in enumerate(rows):
		for column, name in enumerate(line):
			y = 1 - (row + 1) / count
			x = column / count
			board.square(x + gap / 2, y + gap / 2, x + 1 / count - gap / 2,
				y + 1 / count - gap / 2, colors[name])


def flood(board):
	colors = {"R": RED, "Y": YELLOW, "G": GREEN, "P": PURPLE, "O": ORANGE, "B": BLUE}
	squares(board, ("BBYG", "BBPO", "BBBR", "YGBP"), colors)
	# the blue squares are one area
	for x0, y0, x1, y1 in ((0, 0.25, 0.5, 1), (0.02, 0.25, 0.75, 0.5), (0.5, 0, 0.75, 0.5)):
		g = 0.0225
		board.square(x0 + g, y0 + g, x1 - g, y1 - g, BLUE)


def nonogram(board):
	squares(board, (".#.#.", "#####", "#####", ".###.", "..#.."),
		{"#": SKY, ".": (0x5A, 0x69, 0x84)})


def untangle(board):
	points = ((0.1, 0.15), (0.88, 0.1), (0.9, 0.86), (0.2, 0.9), (0.52, 0.5))
	for a, b in ((0, 1), (1, 2), (2, 3), (3, 0), (4, 0), (4, 2), (4, 3)):
		board.line((points[a], points[b]), 0.07, FREE)
	for i, (x, y) in enumerate(points):
		board.disc(x, y, 0.15 if i == 4 else 0.12, GOLD if i == 4 else SKY)


def snake(board):
	way = [(0.12, 0.12), (0.12, 0.5), (0.5, 0.5), (0.5, 0.86), (0.86, 0.86), (0.86, 0.62)]
	width = 0.2
	for i, (a, b) in enumerate(zip(way, way[1:])):
		color = (SEAFOAM, (0x4C, 0xA8, 0xC8), SKY, (0x1C, 0x8E, 0xFF), BLUE)[i]
		board.disc(*a, width / 2, color)
		board.line((a, b), width, color)
	board.disc(*way[-1], width / 2 + 0.03, BLUE)
	for x in (0.81, 0.91):
		board.disc(x, 0.6, 0.038, WHITE, 8)
	board.disc(0.78, 0.2, 0.13, GOLD)


def rockfall(board):
	def ring(cx, cy, r, wide, color, shape):
		count = len(shape)
		points = [(cx + r * q * math.cos(2 * math.pi * i / count),
			cy + r * q * math.sin(2 * math.pi * i / count)) for i, q in enumerate(shape)]
		inner = [(cx + (x - cx) * (1 - wide / r), cy + (y - cy) * (1 - wide / r)) for x, y in points]
		board.add([board.at(*p) for p in points], color, 0.4)
		board.parts.append(([board.at(*p) for p in inner], floor.solid((0x25, 0x4A, 0x78))))

	light = (0x8F, 0xC8, 0xFF)
	ring(0.72, 0.72, 0.27, 0.055, light, (1, 0.86, 1.04, 0.92, 1.05, 0.84, 1, 0.95))
	ring(0.17, 0.8, 0.15, 0.045, light, (1, 0.85, 1.05, 0.9, 1.02, 0.88))
	for x in (0.74, 0.92):
		board.disc(x, 0.22, 0.045, WHITE, 8)
	nose, left, notch, right = (0.58, 0.22), (0.02, 0.44), (0.17, 0.22), (0.02, 0.0)
	board.add([board.at(*p) for p in (nose, left, notch, right)], YELLOW, 0.35)
	board.parts.append(([board.at(*p) for p in (nose, notch, right)],
		floor.solid((0xE0, 0xA0, 0x00))))


ICONS = {"flood/Flood": flood, "nonogram/Nonogram": nonogram, "untangle/Untangle": untangle,
	"snake/Snake": snake, "rockfall/Rockfall": rockfall}


def parts_of(name):
	board = Board()
	ICONS[name](board)
	return board.parts


def main() -> int:
	check = "--check" in sys.argv[1:]
	wrong = 0
	for name in ICONS:
		icon = floor.icon(parts_of(name))
		path = GAMES / f"{name}.rdef"
		block = ("// Written by scripts/generate-store-game-icons.py; do not edit the\n"
			"// bytes by hand.\n"
			"resource vector_icon {\n" + floor.quoted(icon) + "\n};\n")
		text = path.read_text(encoding="utf-8")
		new = floor.replace_icon(text, block, path.name)
		if check and new != text:
			print(f"{path.name}: the icon differs; run scripts/generate-store-game-icons.py")
			wrong = 1
		elif not check:
			path.write_text(new, encoding="utf-8", newline="\n")
		print(f"{path.name}: {len(icon)} bytes")
	return wrong


if __name__ == "__main__":
	raise SystemExit(main())
