#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of Postan, the Mastodon client, and of its sign-in windows.

Chosen by the owner on 29 Dec 2026 (docs/ICONS.md, "The Postan icons"), in
Haiku's perspective with the black line round every part:

	postan            two speech balloons, green behind yellow
	postan-login      a server with the yellow balloon
	postan-browser    a browser window with Haiku's globe
	postan-code       a plate with a code, and a key
	postan-not-found  a server with a warning sign

	python3 scripts/generate-postan-icons.py          write icons/hvif
	python3 scripts/generate-postan-icons.py --check  fail when one differs

Postan itself will live in the repository r5-apps and take the icons from
here. scripts/export-icons.py writes the SVG.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
OUT = SCRIPTS.parent / "icons" / "hvif"

_spec = importlib.util.spec_from_file_location("server_icons",
	SCRIPTS / "generate-server-icons.py")
servers = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(servers)
modern, floor, solid = servers.modern, servers.floor, servers.solid
ellipse, tube, IDENTITY = servers.ellipse, servers.tube, servers.IDENTITY

WHITE, BLACK, GREY = (255, 255, 255), (0, 0, 0), (130, 142, 162)
YELLOW = ((255, 240, 130), (255, 185, 25))		# light at the top, dark below
GREEN = ((150, 235, 130), (45, 165, 60))
SIGN = ((255, 232, 110), (255, 185, 30))
PLATE = (WHITE, (218, 225, 238))
KEY, BLUE, TEXT = (255, 200, 40), (35, 110, 220), (120, 72, 0)

FACE = 44			# the width of a standing thing, in its own units
FRONT = (44, 60)		# its front corner
LINE = 2.1
SMALL_LINE = 3.5		# for a thing that is drawn at 0.62 of its size
SMALL = floor.scaled(0.62, 23, 25)
SERVER_PLACE = (1.084, -5.381, -4.669)


def on(front, width=FACE):
	"""The front of a standing thing: x to the right, y down, on the floor at
	y = 44."""
	fl = floor.Floor(front)
	return lambda x, y: fl.p(width - x, 0, FACE - y)


def slabs(front, depth, groups, line=LINE):
	"""Standing slabs that read as one piece. A group is its convex pieces and
	its colours, light and dark."""
	fl = floor.Floor(front)
	lines, sides, fronts = [], [], []
	for pieces, (light, dark) in groups:
		at = lambda points, v: [fl.p(FACE - x, v, FACE - y) for x, y in points]
		ys = [y for piece in pieces for _, y in at(piece, 0)]
		for piece in pieces:
			whole = floor.hull(at(piece, 0) + at(piece, depth))
			lines.append((floor.grow(whole, line), floor.BLACK))
			sides.append((whole, solid(servers._mix(dark, BLACK, 0.3))))
			fronts.append((at(piece, 0), ("linear", min(ys), max(ys), light, dark)))
	return lines + sides + fronts


def rounded(x0, y0, x1, y1, radius):
	points = []
	for cx, cy, start in ((x1 - radius, y0 + radius, -90), (x1 - radius, y1 - radius, 0),
			(x0 + radius, y1 - radius, 90), (x0 + radius, y0 + radius, 180)):
		points += [(cx + radius * math.cos(math.radians(start + i * 15)),
			cy + radius * math.sin(math.radians(start + i * 15))) for i in range(7)]
	return points


def strokes(at, points, width, colour):
	"""A line through `points`, each piece a shape of its own: a path that
	crosses itself would have holes."""
	return [(tube([at(*a), at(*b)], width), solid(colour))
		for a, b in zip(points, points[1:])]


def balloon(colours, box, tail, front=FRONT, line=LINE):
	return slabs(front, 6, [([rounded(*box, 8), list(tail)], colours)], line)


def conversation() -> bytes:
	front = (38, 61)
	at = on(front)
	parts = balloon(GREEN, (12, -8, 50, 20), ((34, 17), (46, 17), (47, 31)), (46, 55))
	parts += balloon(YELLOW, (0, 10, 34, 36), ((6, 32), (17, 32), (6, 47)), front)
	parts += strokes(at, ((8, 19), (26, 19)), 4.4, TEXT)
	parts += strokes(at, ((8, 26.5), (19, 26.5)), 4.4, TEXT)
	return floor.icon((), [(floor.icon(parts), floor.scaled(0.9745, 5.563, 15.14))])


def login() -> bytes:
	at = on(FRONT)
	parts = balloon(YELLOW, (0, 2, 44, 32), ((8, 28), (22, 28), (9, 44)), line=SMALL_LINE)
	parts += strokes(at, ((9, 12), (35, 12)), 5, TEXT)
	parts += strokes(at, ((9, 21), (28, 21)), 5, TEXT)
	return servers.with_server(floor.icon(parts), SERVER_PLACE, SMALL)


def not_found() -> bytes:
	at = on(FRONT)
	sign = floor.hull(ellipse(22, 5, 4, 4) + ellipse(4.5, 38, 4, 4) + ellipse(39.5, 38, 4, 4))
	parts = slabs(FRONT, 6, [([sign], SIGN)], SMALL_LINE)
	parts += strokes(at, ((22, 14), (22, 26)), 6, BLACK)
	parts.append(([at(*p) for p in ellipse(22, 34.5, 3.4, 3.4)], solid(BLACK)))
	return servers.with_server(floor.icon(parts), SERVER_PLACE, SMALL)


def browser() -> bytes:
	width, height, depth = 42, 36, 4
	fl = floor.Floor((47, 61))
	at = lambda x, y: fl.p(width * (1 - x), 0, height * (1 - y))
	body = (0, width, 0, depth, 0, height)
	parts = [(fl.cast(modern.corners(body)), floor.SHADOW)]
	parts += servers._box(fl, body, (246, 248, 252))
	parts += [servers._row(at, 0, 0, 1, 0.2, (150, 162, 184)),
		servers._row(at, 0.05, 0.055, 0.12, 0.145, (255, 205, 70)),
		servers._row(at, 0.18, 0.05, 0.94, 0.15, WHITE)]
	return floor.icon((), [(floor.icon((), [(floor.icon(parts), IDENTITY),
		modern.globe(0.78, 28, 39)]), floor.scaled(0.9941, -1.727, -0.001728))])


def code() -> bytes:
	at = on(FRONT)
	plate = slabs(FRONT, 4, [([rounded(-2, 8, 46, 36, 4)], PLATE)])
	for x, lines in ((4, (((0, 0), (6, 0), (2.4, 10)),)),			# 7
			(17, (((0, 0), (0, 10)), ((6, 0), (0, 5.6), (6, 10)))),		# K
			(30, (((5, 10), (5, 0), (0, 7), (7, 7)),))):			# 4
		for line in lines:
			plate += strokes(at, [(x + a * 1.2, 16 + b * 1.2) for a, b in line], 3.6, BLUE)
	key = servers.solids(FRONT, 40, 3.4, [
		([(12, 10), (34, 10), (34, 14.4), (12, 14.4)], KEY),
		([(28, 4), (31.6, 4), (31.6, 11), (28, 11)], KEY),
		([(22, 5.6), (25.4, 5.6), (25.4, 11), (22, 11)], KEY),
		(ellipse(8, 12, 8, 8.6, 24), KEY)])
	return floor.icon((), [(floor.icon((), [(floor.icon(plate), IDENTITY),
		(key, floor.scaled(0.8261, -5.569, 13.7))]), floor.scaled(1.062, 5.31, 0.7937))])


ICONS = {"postan": conversation, "postan-login": login, "postan-browser": browser,
	"postan-code": code, "postan-not-found": not_found}


def main() -> int:
	check, wrong = "--check" in sys.argv[1:], 0
	for name, draw in ICONS.items():
		path, data = OUT / f"{name}.hvif", draw()
		if check:
			if not path.exists() or path.read_bytes() != data:
				print(f"{path.name} differs; run scripts/generate-postan-icons.py")
				wrong = 1
		else:
			path.write_bytes(data)
			print(f"{path.name}: {len(data)} bytes")
	return wrong


if __name__ == "__main__":
	raise SystemExit(main())
