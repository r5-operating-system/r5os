#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of Memory, MIDI Monitor, MusicCollection, Wi-Fi and Bluetooth.

The first three had another program's icon (Haiku's Pairs, the MIDI server
and MediaPlayer); Wi-Fi was flat and Bluetooth had a pale shadow. Chosen by
the owner on 22 Dec 2026 (docs/design/ICON-PERSPECTIVE.md, section 23):

	E1  Memory: four cards, a pair of them open
	N1  MIDI Monitor: a keyboard with a note
	U3  MusicCollection: three albums in a row
	F2  Wi-Fi and B2 Bluetooth: the sign on a blue board, two of a kind

They are drawn on Haiku's floor axes with scripts/floor_icon.py.

	python3 scripts/generate-program-icons.py          write the icons
	python3 scripts/generate-program-icons.py --check  fail when one differs

The Bluetooth icon is also that of the bluetooth_server.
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


modern = _load("modern_icons", "generate-modern-icons.py")
info, old, floor = modern.info, modern.old, modern.floor
solid, linear, BLACK, SHADOW = floor.solid, floor.linear, floor.BLACK, floor.SHADOW

WHITE = solid((255, 255, 255))
RED = solid((225, 45, 45))
# top colours, left side, right side
CARD = (((255, 255, 255), (230, 236, 244)), (200, 208, 220), (160, 168, 182))
BACK = (((120, 190, 255), (30, 110, 220)), (20, 80, 170), (14, 56, 124))
BACK_EDGE, BACK_FIELD = solid((235, 244, 255)), solid((60, 140, 235))
KEYBOARD = (((96, 102, 114), (56, 61, 72)), (44, 48, 57), (24, 27, 33))
KEY_WHITE, KEY_BLACK = solid((250, 251, 253)), solid((16, 18, 22))
# albums: front colours, top, right side; the first stands at the back
ALBUMS = (
	(((255, 220, 110), (240, 170, 20)), (210, 140, 10), (150, 96, 0)),
	(((255, 150, 120), (225, 60, 60)), (190, 40, 40), (130, 20, 25)),
	(((120, 190, 255), (30, 110, 220)), (24, 88, 180), (14, 56, 124)),
)
BOARD_FRONT = ((96, 176, 250), (16, 92, 205))
BOARD_LIT, BOARD_DARK = (170, 216, 255), (14, 56, 124)


def _rect(at, x0, y0, x1, y1):
	return [at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)]


def _disc(at, x, y, r, count=20):
	return [at(*p) for p in old.circle(x, y, r, count)]


def note(at, x, y, size, fill):
	"""Two notes under one beam, their middle at x, y."""
	def head(cx, cy):
		return [at(cx + size * 0.187 * math.cos(t), cy + size * 0.13 * math.sin(t))
			for t in (2 * math.pi * k / 24 for k in range(24))]

	def point(dx, dy):
		return at(x + dx * size, y + dy * size)

	def stem(dx, top, bottom):
		return [point(dx, top), point(dx + 0.06, top), point(dx + 0.06, bottom), point(dx, bottom)]

	return [(head(x - 0.25 * size, y + 0.38 * size), fill),
		(head(x + 0.27 * size, y + 0.28 * size), fill),
		(stem(-0.13, -0.4, 0.38), fill), (stem(0.38, -0.5, 0.28), fill),
		([point(-0.13, -0.42), point(0.44, -0.52), point(0.44, -0.32), point(-0.13, -0.22)], fill)]


# --- Memory -----------------------------------------------------------------------

def _heart(at, x, y, r):
	return [at(x + r * 16 * math.sin(t) ** 3 / 17,
			y - r * (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t)
				- math.cos(4 * t)) / 17)
		for t in (2 * math.pi * k / 40 for k in range(40))]


def memory() -> bytes:
	fl = floor.Floor((33.5, 59.5))
	SIDE, GAP, T = 16.0, 2.8, 2.6
	whole = 2 * SIDE + GAP
	parts = [(fl.cast(modern.corners((0, whole, 0, whole, 0, 3))), SHADOW)]
	# from the back to the front
	for column, row, is_open in ((1, 1, True), (0, 1, False), (1, 0, False), (0, 0, True)):
		u, v = column * (SIDE + GAP), row * (SIDE + GAP)
		top, left, right = CARD if is_open else BACK
		parts += modern.lined_box(fl, (u, u + SIDE, v, v + SIDE, 0, T), top, left, right)

		def at(x, y, u=u, v=v):
			return fl.p(u + SIDE * (1 - x), v + SIDE * (1 - y), T)

		if is_open:
			parts.append((_heart(at, 0.5, 0.5, 0.33), RED))
		else:
			parts += [(_rect(at, 0.14, 0.14, 0.86, 0.86), BACK_EDGE),
				(_rect(at, 0.21, 0.21, 0.79, 0.79), BACK_FIELD)]
	return floor.icon(parts)


# --- MIDI Monitor -----------------------------------------------------------------

def midi_monitor() -> bytes:
	fl = floor.Floor((41.5, 60.5))
	W, L, T, KEYS = 42.0, 25.0, 5.0, 7
	key, far = (W - 3) / KEYS, L * 0.6

	def flat(u0, v0, u1, v1):
		return info._flat(fl, u0, v0, u1, v1, T)

	body = (0, W, 0, L, 0, T)
	parts = [(fl.cast(modern.corners(body)), SHADOW)] + modern.lined_box(fl, body, *KEYBOARD)
	parts.append((flat(1.2, 1, W - 1.2, far), KEY_BLACK))
	for k in range(KEYS):
		u = 1.5 + k * key
		parts.append((flat(u + 0.25, 1.3, u + key - 0.25, far - 0.3), KEY_WHITE))
	for k in (1, 2, 4, 5, 6):
		u = 1.5 + k * key
		parts.append((flat(u - key * 0.32, far * 0.42, u + key * 0.32, far - 0.3), KEY_BLACK))
	parts.append((flat(W * 0.5, far + 2, W - 3, L - 2), solid((120, 200, 255))))
	for k, colour in enumerate((modern.GREEN, modern.AMBER, (240, 80, 70))):
		parts.append((_disc(lambda u, v: fl.p(u, v, T), W * 0.12 * (k + 1), (far + L) / 2, 1.5),
			solid(colour)))
	return floor.icon(parts + note(lambda x, y: (x, y), 22, 17, 24, BLACK))


# --- MusicCollection --------------------------------------------------------------

def music_collection() -> bytes:
	SIDE, DEPTH = 31.0, 2.5
	parts = []
	for front, (colours, top, right) in zip(((53, 48), (43, 54.5), (33, 61)), ALBUMS):
		fl = floor.Floor(front)
		album = (0, SIDE, 0, DEPTH, 0, SIDE)
		parts += [(fl.cast(modern.corners(album)), SHADOW), (fl.box_outline(*album), BLACK)]
		f_left, f_right, f_top = fl.box(*album)
		parts += [(f_left, linear(f_left, *colours)), (f_right, solid(right)),
			(f_top, linear(f_top, *colours))]
	return floor.icon(parts + note(
		lambda x, y: fl.p(SIDE * (1 - x), 0, SIDE * (1 - y)), 0.5, 0.52, 0.72, WHITE))


# --- Wi-Fi and Bluetooth ----------------------------------------------------------

BOARD_W, BOARD_H, BOARD_D, BOARD_R = 40.0, 38.0, 6.0, 9.0


def board(sign) -> bytes:
	"""A standing blue board with round corners; sign(at) draws on it, x to
	the right and y down from its upper left corner."""
	fl = floor.Floor((43.0, 61.5))
	W, H, D, R = BOARD_W, BOARD_H, BOARD_D, BOARD_R
	STEPS = 8
	shape = []
	for cx, cy, start in ((W - R, R, 270), (W - R, H - R, 0), (R, H - R, 90), (R, R, 180)):
		shape += old.circle(cx, cy, R, STEPS, math.radians(start), math.radians(start + 90))

	def at(x, y, v=0.0):
		return fl.p(W - x, v, H - y)

	front = [at(*p) for p in shape]
	parts = [(fl.cast([(W - x, v, H - y) for x, y in shape for v in (0, D)]), SHADOW),
		(floor.grow(floor.hull(front + [at(x, y, D) for x, y in shape]), floor.OUTLINE), BLACK)]
	# the sides the viewer sees, one piece for the light and one for the dark
	for lit, colour in ((True, BOARD_LIT), (False, BOARD_DARK)):
		edge = [p for p in _seen_edge(shape) if p[2] == lit]
		if edge:
			line = [edge[0][0]] + [p[1] for p in edge]
			parts.append(([at(*p) for p in line] + [at(*p, D) for p in reversed(line)],
				solid(colour)))
	parts.append((front, linear(front, *BOARD_FRONT)))
	return floor.icon(parts + sign(at))


def _seen_edge(shape):
	"""The edges of the board whose side faces the viewer, in order round it,
	as (from, to, faces up). On the picture the depth goes up and right."""
	def on_picture(p):
		return (-p[0] * floor.U[0], p[1] - p[0] * floor.U[1])

	edges = []
	count = len(shape)
	for i in range(count):
		a, b = shape[i], shape[(i + 1) % count]
		if math.dist(a, b) < 1e-6:
			continue
		(ax, ay), (bx, by) = on_picture(a), on_picture(b)
		length = math.hypot(bx - ax, by - ay)
		# outward: the shape goes round clockwise, y down
		nx, ny = (by - ay) / length, -(bx - ax) / length
		seen = nx * floor.V[0] + ny * floor.V[1] > 1e-6
		edges.append((a, b, ny < -0.55) if seen else None)
	first = next(i for i in range(len(edges)) if edges[i] and not edges[i - 1])
	return [e for e in edges[first:] + edges[:first] if e]


def _stroke(at, points, width):
	"""A white line through `points` with round ends and joins."""
	parts = []
	for (ax, ay), (bx, by) in zip(points, points[1:]):
		length = math.dist((ax, ay), (bx, by))
		nx, ny = -(by - ay) / length * width / 2, (bx - ax) / length * width / 2
		parts.append(([at(ax + nx, ay + ny), at(bx + nx, by + ny), at(bx - nx, by - ny),
			at(ax - nx, ay - ny)], WHITE))
	return parts + [(_disc(at, x, y, width / 2), WHITE) for x, y in points]


def _wifi_sign(at):
	cx, cy, width, reach = 20.0, 29.0, 3.6, 48
	parts = [(_disc(at, cx, cy, 2.9, 32), WHITE)]
	start, end = math.radians(270 - reach), math.radians(270 + reach)
	for radius in (8.0, 14.5, 21.0):
		outer = old.circle(cx, cy, radius + width / 2, 20, start, end)
		inner = old.circle(cx, cy, radius - width / 2, 20, end, start)
		parts.append(([at(*p) for p in outer + inner], WHITE))
		for angle in (start, end):
			parts.append((_disc(at, cx + radius * math.cos(angle), cy + radius * math.sin(angle),
				width / 2), WHITE))
	return parts


def _bluetooth_sign(at):
	cx, cy, s = BOARD_W / 2, BOARD_H / 2, 13.0
	side = 0.48 * s
	return _stroke(at, [(cx - side, cy - s / 2), (cx + side, cy + s / 2), (cx, cy + s),
		(cx, cy - s), (cx + side, cy - s / 2), (cx - side, cy + s / 2)], 3.6)


def wifi() -> bytes:
	return board(_wifi_sign)


def bluetooth() -> bytes:
	return board(_bluetooth_sign)


# --- writing ----------------------------------------------------------------------

# the icon, its rdef, Haiku's rdef when R5's is a copy, what it is
ICONS = (
	(memory, "distro/apps/memory/Memory.rdef", None, "Four cards, a pair of them open"),
	(midi_monitor, "distro/apps/midimonitor/MidiMonitor.rdef", None, "A keyboard with a note"),
	(music_collection, "distro/rest/src/apps/musiccollection/MusicCollection.rdef",
		"haiku/src/apps/musiccollection/MusicCollection.rdef", "Three albums in a row"),
	(wifi, "distro/wifi/app/WiFi.rdef", None, "The Wi-Fi sign on a blue board"),
	(bluetooth, "distro/bluetooth/app/Bluetooth.rdef",
		"haiku/src/preferences/bluetooth/Bluetooth.rdef", "The Bluetooth sign on a blue board"),
	(bluetooth, "distro/bluetooth/server/bluetooth_server.rdef", None,
		"The Bluetooth sign on a blue board"),
)


def wanted_text(path: pathlib.Path, haiku, data: bytes, what: str) -> str:
	if haiku is None and not path.is_file():
		raise SystemExit(f"{path} is missing")
	return modern.wanted_text(path, haiku, data, (), what).replace(
		"scripts/generate-modern-icons.py; do\n", "scripts/generate-program-icons.py; do\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for make, file, haiku, what in ICONS:
		path = ROOT / file
		text = wanted_text(path, haiku, make(), what)
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{file}: " + ("current" if live == text
				else "differs; run scripts/generate-program-icons.py"))
			status |= live != text
			continue
		path.parent.mkdir(parents=True, exist_ok=True)
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{file}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
