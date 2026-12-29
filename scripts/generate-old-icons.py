#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of five programs that drew objects of BeOS's time.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 20), drawn like R5's other program icons with scripts/floor_icon.py
(Haiku's floor axes, the black line round each part, one shadow):

	tv             V3  a wide 16:9 television on two feet, a landscape on it
	               (was a CRT television with an antenna)
	SoundRecorder  R5  a handheld digital recorder: a grille, a small screen
	               with a sound wave, a red button (was a cassette deck)
	ShowImage      P2  two photos lying on the floor, the top one with a
	               landscape (was a slide projector)
	SerialConnect  S1  a USB-C plug with its cable (was a beige computer
	               with a serial cable)
	MediaConverter M2b a blue film tile, an arrow, an orange sound tile
	               (was a VHS tape with a gear)

	python3 scripts/generate-old-icons.py          write them
	python3 scripts/generate-old-icons.py --check  fail when one differs

Each icon is the vector_icon of a copy of the program's Haiku rdef under
distro/rest/src/apps/ (an SPDX header naming Haiku, Inc., the icon in an
MIT snippet, the rest unchanged), made from origin/main's haiku/ file when
it is not there yet.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import subprocess
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)
solid, linear, BLACK, SHADOW = floor.solid, floor.linear, floor.BLACK, floor.SHADOW

WHITE = (240, 244, 250)
RED = ((255, 110, 100), (200, 20, 20))
METAL = ((236, 240, 246), (150, 160, 174))
METAL_L, METAL_R = (200, 206, 216), (118, 126, 140)
GRAPHITE = ((96, 102, 114), (40, 44, 52))
GRAPHITE_L, GRAPHITE_R = (70, 76, 88), (34, 38, 46)
PAPER = ((255, 255, 255), (0xE6, 0xEC, 0xF4))
PAPER_L, PAPER_R = (214, 218, 226), (172, 178, 190)
SKY = ((60, 150, 255), (170, 210, 255))
HILL = ((120, 200, 80), (50, 140, 50))
SUN = (255, 203, 0)
LCD = ((200, 226, 255), (150, 196, 240))
BLUE = ((0x9C, 0xC8, 0xFF), (0x00, 0x6A, 0xD6))
BLUE_L, BLUE_R = (40, 120, 220), (10, 70, 160)
ORANGE = ((255, 190, 90), (240, 120, 20))
ORANGE_L, ORANGE_R = (230, 130, 30), (180, 90, 10)


def circle(cx, cy, r, n=40, a0=0.0, a1=2 * math.pi):
	return [(cx + r * math.cos(a0 + (a1 - a0) * i / n), cy + r * math.sin(a0 + (a1 - a0) * i / n))
		for i in range(n + (0 if a1 - a0 >= 2 * math.pi else 1))]


def cylinder(fl, cu, cv, r, h0, h1, top, side, outline=True):
	"""An upright cylinder: its outline, its side, its top ellipse."""
	ring = circle(cu, cv, r)
	bottom = [fl.p(u, v, h0) for u, v in ring]
	upper = [fl.p(u, v, h1) for u, v in ring]
	parts = []
	if outline:
		parts.append((floor.grow(floor.hull(bottom + upper), floor.OUTLINE), BLACK))
	body = floor.hull(bottom + upper)
	parts.append((body, linear(body, *side) if isinstance(side[0], tuple) else solid(side)))
	parts.append((upper, linear(upper, *top) if isinstance(top[0], tuple) else solid(top)))
	return parts


def box(fl, u0, u1, v0, v1, h0, h1, top, left, right, outline=True):
	parts = [(fl.box_outline(u0, u1, v0, v1, h0, h1), BLACK)] if outline else []
	f_left, f_right, f_top = fl.box(u0, u1, v0, v1, h0, h1)
	return parts + [(f_left, solid(left)), (f_right, solid(right)), (f_top, linear(f_top, *top))]


def landscape(to, sun=(0.72, 0.28), hill=True):
	"""Sky, sun and a hill on a picture whose corners `to(x, y)` maps,
	x and y from 0 to 1 (y down)."""
	sky = [to(0, 0), to(1, 0), to(1, 1), to(0, 1)]
	parts = [(sky, linear(sky, *SKY))]
	parts.append(([to(*p) for p in circle(sun[0], sun[1], 0.11)], solid(SUN)))
	if hill:
		h = [to(x, y) for x, y in circle(0.35, 1.25, 0.75, 40, math.pi, 2 * math.pi)]
		parts.append((floor.clip(h, sky), linear(h, *HILL)))
		h = [to(x, y) for x, y in circle(0.95, 1.3, 0.6, 40, math.pi, 2 * math.pi)]
		parts.append((floor.clip(h, sky), linear(h, (90, 180, 70), (40, 120, 40))))
	return parts


def tv_panel(fl, W, H0, H1, D=2.0, bezel=1.2):
	parts = [(fl.box_outline(0, W, 0, D, H0, H1), BLACK)]
	f_left, f_right, f_top = fl.box(0, W, 0, D, H0, H1)
	parts += [(f_left, solid((24, 26, 30))), (f_right, solid((90, 96, 108))),
		(f_top, linear(f_top, (70, 76, 88), (30, 33, 40)))]

	def to(x, y):
		return fl.p(W - bezel - (W - 2 * bezel) * x, 0, H1 - bezel - (H1 - H0 - 2 * bezel) * y)
	return parts + landscape(to)


def tv():
	fl = floor.Floor((44, 57))
	W, H0, H1 = 40.0, 5.0, 28.0
	feet = [(3, 7), (W - 7, W - 3)]
	cast = [(u, v, h) for u in (0, W) for v in (0, 2) for h in (H0, H1)]
	cast += [(u, v, 0) for a, b in feet for u in (a, b) for v in (-3, 7)]
	parts = [(fl.cast(cast), SHADOW)]
	for a, b in feet:
		foot = [(a, -3, 0), (b, -3, 0), (b, 7, 0), (a, 7, 0)]
		top = [(a + 1.5, 0.5, H0), (b - 1.5, 0.5, H0), (b - 1.5, 1.5, H0), (a + 1.5, 1.5, H0)]
		pts = [fl.p(*q) for q in foot + top]
		parts.append((floor.grow(floor.hull(pts), floor.OUTLINE), BLACK))
		parts.append((floor.hull(pts), linear(floor.hull(pts), (200, 206, 216), (110, 118, 132))))
	return floor.icon(parts + tv_panel(fl, W, H0, H1))


def soundrecorder():
	"""A handheld digital recorder standing up: a grille on top, a small
	screen with a wave, a red button."""
	fl = floor.Floor((38, 60))
	W, D, H = 20.0, 6.0, 42.0
	parts = [(fl.cast([(u, v, H) for u in (0, W) for v in (0, D)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, D + 1.5)]), SHADOW)]
	parts.append((fl.box_outline(0, W, 0, D, 0, H), BLACK))
	for h0, h1, top, left, right in ((0, 30, GRAPHITE, GRAPHITE_L, GRAPHITE_R), (30, H, METAL, METAL_L, METAL_R)):
		f_left, f_right, f_top = fl.box(0, W, 0, D, h0, h1)
		parts += [(f_left, solid(left)), (f_right, solid(right)), (f_top, linear(f_top, *top))]
	for k in range(5):
		h = 32 + k * 2
		parts.append((fl.face([(W - 2, 0, h), (2, 0, h), (2, 0, h + 0.7), (W - 2, 0, h + 0.7)]), solid((120, 128, 142))))
	scr = fl.face([(W - 3, 0, 18), (3, 0, 18), (3, 0, 29), (W - 3, 0, 29)])
	parts.append((scr, linear(scr, *LCD)))
	for k, a in enumerate([2, 5, 8, 4, 9, 6, 3, 7, 4, 2]):
		u = W - 4.5 - k * 1.3
		parts.append((fl.face([(u, 0, 23.5 - a / 2), (u - 0.7, 0, 23.5 - a / 2), (u - 0.7, 0, 23.5 + a / 2), (u, 0, 23.5 + a / 2)]), solid((0, 106, 214))))
	ring = [fl.p(W / 2 + 4 * math.cos(t), 0, 9 + 4 * math.sin(t)) for t in (i * math.pi / 16 for i in range(32))]
	parts.append((ring, linear(ring, *RED)))
	return floor.icon(parts)


def showimage():
	"""Two photos lying on the floor, the top one with a landscape."""
	fl = floor.Floor((35, 60))
	parts = []
	W, L, T = 30.0, 23.0, 1.2
	parts.append((fl.cast([(u, v, T * 2 + 1) for u in (0, W) for v in (0, L + 8)]
		+ [(u, v, 0) for u in (-1.5, W + 4) for v in (-1.5, L + 9.5)]), SHADOW))
	# the lower photo, turned a little
	turn = math.radians(-10)
	def rot(u, v, cu=W / 2 + 2, cv=L / 2 + 6):
		du, dv = u - W / 2, v - L / 2
		return (cu + du * math.cos(turn) - dv * math.sin(turn), cv + du * math.sin(turn) + dv * math.cos(turn))
	lower = [rot(u, v) for u, v in ((0, 0), (W, 0), (W, L), (0, L))]
	top = [fl.p(u, v, T) for u, v in lower]
	bot = [fl.p(u, v, 0) for u, v in lower]
	parts.append((floor.grow(floor.hull(top + bot), floor.OUTLINE), BLACK))
	parts.append((floor.hull(top + bot), solid(PAPER_R)))
	parts.append((top, linear(top, *PAPER)))
	parts += box(fl, 0, W, 0, L, T, 2 * T, PAPER, PAPER_L, PAPER_R)
	m = 2.6
	parts += landscape(lambda x, y: fl.p(W - m - (W - 2 * m) * x, L - m - (L - 2 * m) * y, 2 * T))
	return floor.icon(parts)


def plug_parts(fl, u0=0.0, v0=0.0):
	"""A USB-C plug with its cable, lying along u."""
	parts = []
	# the cable, behind
	cable = [(u0 + 26, v0 + 2.2), (u0 + 34, v0 + 2.2), (u0 + 46, v0 + 10), (u0 + 46, v0 + 14.5),
		(u0 + 43.5, v0 + 14.5), (u0 + 43.5, v0 + 11), (u0 + 32.5, v0 + 4.6), (u0 + 26, v0 + 4.6)]
	pts = [fl.p(u, v, 1.6) for u, v in cable]
	parts.append((floor.grow(pts, floor.OUTLINE), BLACK))
	parts.append((pts, solid((50, 54, 62))))
	parts += box(fl, u0 + 9, u0 + 27, v0, v0 + 6.8, 0, 4.6, GRAPHITE, GRAPHITE_L, GRAPHITE_R)
	parts += box(fl, u0, u0 + 9.5, v0 + 0.9, v0 + 5.9, 0.9, 3.7, METAL, METAL_L, METAL_R)
	parts.append((fl.face([(u0 + 0.6, v0 + 0.9, 2.0), (u0 + 0.6, v0 + 5.9, 2.0),
		(u0 + 0.6, v0 + 5.9, 2.6), (u0 + 0.6, v0 + 0.9, 2.6)]), solid((30, 30, 34))))
	return parts


def serialconnect():
	fl = floor.Floor((47, 46))
	parts = [(fl.cast([(u, v, 5) for u in (0, 46) for v in (0, 15)]), SHADOW)]
	return floor.icon(parts + plug_parts(fl))


def flat(fl, pts, h):
	return [fl.p(u, v, h) for u, v in pts]


def outlined(poly, fill):
	return [(floor.grow(poly, floor.OUTLINE), BLACK), (poly, fill)]


def straight_arrow(u0, u1, v, w):
	hw = w / 2
	return [(u0, v - hw), (u1 - w * 1.3, v - hw), (u1 - w * 1.3, v - w * 1.2), (u1, v),
		(u1 - w * 1.3, v + w * 1.2), (u1 - w * 1.3, v + hw), (u0, v + hw)]


def play(fl, cu, cv, h, s):
	return [fl.p(cu - s * 0.5, cv - s * 0.6, h), fl.p(cu - s * 0.5, cv + s * 0.6, h), fl.p(cu + s * 0.6, cv, h)][::-1]


def note(fl, cu, cv, h, s):
	"""A music note lying on a card; the stem points away (towards -v)."""
	head = [fl.p(cu + s * 0.32 * math.cos(t), cv + s * 0.24 * math.sin(t), h) for t in (i * math.pi / 12 for i in range(24))]
	stem = [fl.p(cu + s * 0.22, cv, h), fl.p(cu + s * 0.36, cv, h), fl.p(cu + s * 0.36, cv - s * 1.1, h), fl.p(cu + s * 0.22, cv - s * 1.1, h)]
	flag = [fl.p(cu + s * 0.22, cv - s * 1.1, h), fl.p(cu + s * 0.75, cv - s * 0.85, h), fl.p(cu + s * 0.75, cv - s * 0.65, h), fl.p(cu + s * 0.36, cv - s * 0.85, h)]
	return [(head, solid((255, 255, 255))), (stem, solid((255, 255, 255))), (flag, solid((255, 255, 255)))]


def card(fl, u0, v0, W, L, T, top, left, right):
	return box(fl, u0, u0 + W, v0, v0 + L, 0, T, top, left, right)


def mediaconverter():
	"""A blue film tile and an orange sound tile, an arrow from one to the other."""
	fl = floor.Floor((44, 60))
	W, L, T, gap = 19.0, 19.0, 6.0, 7.0
	U = 2 * W + gap
	parts = [(fl.cast([(u, v, T) for u in (0, U) for v in (0, L)] + [(u, v, 0) for u in (-1.5, U) for v in (-1.5, L + 1.5)]), SHADOW)]
	parts += card(fl, W + gap, 0, W, L, T, BLUE, BLUE_L, BLUE_R)
	parts += [(play(fl, W + gap + W / 2, L / 2, T, 10), solid((255, 255, 255)))]
	parts += card(fl, 0, 0, W, L, T, ORANGE, ORANGE_L, ORANGE_R)
	parts += note(fl, W / 2 - 1.5, L / 2 + 4, T, 9.5)
	# from the film (blue) to the sound (orange)
	a, b = W - 2.5, W + gap + 2.0
	arrow = [(a + b - u, v) for u, v in straight_arrow(a, b, L / 2, 4.4)][::-1]
	parts += outlined(flat(fl, arrow, T), solid((255, 255, 255)))
	return floor.icon(parts)


ICONS = {
	"tv": (tv, "haiku/src/apps/tv/tv.rdef",
		"tv: a wide television on two feet"),
	"soundrecorder": (soundrecorder, "haiku/src/apps/soundrecorder/SoundRecorder.rdef",
		"SoundRecorder: a handheld digital recorder"),
	"showimage": (showimage, "haiku/src/apps/showimage/ShowImage.rdef",
		"ShowImage: two photos with a landscape"),
	"serialconnect": (serialconnect, "haiku/src/apps/serialconnect/SerialConnect.rdef",
		"SerialConnect: a USB-C plug with its cable"),
	"mediaconverter": (mediaconverter, "haiku/src/apps/mediaconverter/MediaConverter.rdef",
		"MediaConverter: a film tile, an arrow, a sound tile"),
}

HAIKU_HEADER = (
	"/*\n"
	" * SPDX-FileCopyrightText: Haiku, Inc.\n"
	" * SPDX-License-Identifier: MIT\n"
	" *\n"
	" * {where}, copied into R5; Haiku's file has no header of its\n"
	" * own. The program icon is R5's, in the MIT snippet below.\n"
	" */\n")


def snippet(what: str) -> str:
	return ("// SPDX-SnippetBegin\n"
		"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
		"// SPDX-License-Identifier: MIT\n"
		f"// {what} (owner, 20 Dec 2026). Written by\n"
		"// scripts/generate-old-icons.py; do not edit the bytes by hand.\n")


def wanted_text(copy: pathlib.Path, haiku: str, data: bytes, what: str) -> str:
	if copy.is_file():
		text = copy.read_text(encoding="utf-8")
	else:
		text = subprocess.run(["git", "-C", str(ROOT), "show", "origin/main:" + haiku],
			check=True, capture_output=True).stdout.decode("utf-8").replace("\r\n", "\n")
		text = HAIKU_HEADER.format(where=haiku) + text
	block = snippet(what) + "resource vector_icon {\n" + floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n"
	text = floor.replace_icon(text, block, copy.name)
	# Haiku's files have spaces at some line ends; git diff --check refuses them
	return "\n".join(line.rstrip() for line in text.rstrip("\n").split("\n")) + "\n"


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for name, (make, haiku, what) in ICONS.items():
		copy = ROOT / haiku.replace("haiku/src/", "distro/rest/src/", 1)
		data = make()
		text = wanted_text(copy, haiku, data, what)
		relative = copy.relative_to(ROOT).as_posix()
		if check:
			live = copy.read_text(encoding="utf-8") if copy.is_file() else ""
			print(f"{relative}: {'current' if live == text else 'differs; run scripts/generate-old-icons.py'}")
			status |= live != text
			continue
		copy.parent.mkdir(parents=True, exist_ok=True)
		copy.write_text(text, encoding="utf-8", newline="\n")
		print(f"{relative}: {len(data)} bytes")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
