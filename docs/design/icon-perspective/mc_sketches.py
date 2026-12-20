# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""MediaConverter, round 1 (owner, 20 Dec 2026): its icon is a VHS tape
with a gear. Real HVIF with floor_icon.py, helpers from old4_sketches."""
import math
import old4_sketches as o
from old4_sketches import floor, solid, linear, BLACK, SHADOW, box, cylinder, circle, landscape

BLUE = ((0x9C, 0xC8, 0xFF), (0x00, 0x6A, 0xD6))
BLUE_L, BLUE_R = (40, 120, 220), (10, 70, 160)
DARKC = ((70, 76, 88), (24, 26, 30))
DARK_L, DARK_R = (40, 44, 52), (22, 24, 28)
ORANGE = ((255, 190, 90), (240, 120, 20))
GREEN = ((150, 230, 120), (40, 160, 60))


def flat(fl, pts, h):
	return [fl.p(u, v, h) for u, v in pts]


def outlined(poly, fill):
	return [(floor.grow(poly, floor.OUTLINE), BLACK), (poly, fill)]


def arc_arrow(cu, cv, r, w, a0, a1, head=1.0, n=24):
	"""A curved arrow band in floor coordinates, from a0 to a1 (radians)."""
	outer = [(cu + (r + w / 2) * math.cos(a0 + (a1 - a0) * i / n), cv + (r + w / 2) * math.sin(a0 + (a1 - a0) * i / n)) for i in range(n + 1)]
	inner = [(cu + (r - w / 2) * math.cos(a0 + (a1 - a0) * i / n), cv + (r - w / 2) * math.sin(a0 + (a1 - a0) * i / n)) for i in range(n + 1)]
	d = 1 if a1 > a0 else -1
	tip_a = a1 + d * head * w / r * 1.4
	tip = (cu + r * math.cos(tip_a), cv + r * math.sin(tip_a))
	wo = (cu + (r + w * 1.1) * math.cos(a1), cv + (r + w * 1.1) * math.sin(a1))
	wi = (cu + (r - w * 1.1) * math.cos(a1), cv + (r - w * 1.1) * math.sin(a1))
	return outer + [wo, tip, wi] + inner[::-1]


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


def M1():
	"""A clapperboard standing, a round arrow at its foot."""
	fl = floor.Floor((38, 50))
	W, D, H = 28.0, 4.0, 20.0
	parts = [(fl.cast([(u, v, h) for u in (0, W) for v in (0, D) for h in (H + 9,)] + [(u, v, 0) for u in (-1.5, W) for v in (-1.5, D + 1.5)]), SHADOW)]
	parts += box(fl, 0, W, 0, D, 0, H, DARKC, DARK_L, DARK_R)
	# the arm, open: hinged at u = W, lifted at u = 0
	lift = 7.0
	front = [(0, 0, H + 1 + lift), (W, 0, H + 1), (W, 0, H + 5), (0, 0, H + 5 + lift)]
	back = [(u, D, h) for u, _, h in front]
	pts = [fl.p(*q) for q in front + back]
	parts.append((floor.grow(floor.hull(pts), floor.OUTLINE), BLACK))
	parts.append((floor.hull(pts), solid((30, 32, 38))))
	parts.append((fl.face(front), solid((30, 32, 38))))
	for k in range(4):
		a, b = 2 + k * 7.5, 5.5 + k * 7.5
		def hh(u, base):
			return base + lift * (1 - u / W)
		parts.append((fl.face([(a, 0, hh(a, H + 1)), (b, 0, hh(b, H + 1)), (b + 2, 0, hh(b + 2, H + 5)), (a + 2, 0, hh(a + 2, H + 5))]), solid((245, 245, 245))))
	# a white line and a slate field on the front
	parts.append((fl.face([(W - 2, 0, H - 4), (2, 0, H - 4), (2, 0, H - 3.2), (W - 2, 0, H - 3.2)]), solid((230, 230, 230))))
	parts.append((fl.face([(W - 2, 0, 9), (2, 0, 9), (2, 0, 9.8), (W - 2, 0, 9.8)]), solid((230, 230, 230))))
	# a round arrow lying in front
	ring = arc_arrow(-8, -2, 6.5, 3.0, math.radians(200), math.radians(500))
	parts += outlined(flat(fl, ring, 0.0), linear(flat(fl, ring, 0), *ORANGE))
	return floor.icon(parts)


def card(fl, u0, v0, W, L, T, top, left, right):
	return box(fl, u0, u0 + W, v0, v0 + L, 0, T, top, left, right)


def M2():
	"""Two cards on the floor, a film card and a music card, an arrow from one
	to the other."""
	fl = floor.Floor((40, 57))
	W, L, T = 16.0, 16.0, 3.0
	parts = [(fl.cast([(u, v, T) for u in (0, 40) for v in (0, L)] + [(u, v, 0) for u in (-1.5, 40) for v in (-1.5, L + 1.5)]), SHADOW)]
	parts += card(fl, 24, 0, W, L, T, BLUE, BLUE_L, BLUE_R)
	parts += [(play(fl, 32, L / 2, T, 8), solid((255, 255, 255)))]
	parts += card(fl, 0, 0, W, L, T, ORANGE, (230, 130, 30), (180, 90, 10))
	parts += note(fl, 7, L / 2 + 3.5, T, 8)
	arrow = straight_arrow(15.5, 25, L / 2, 3.6)
	arrow = [(u, v) for u, v in arrow]
	parts += outlined(flat(fl, arrow, T), solid((255, 255, 255)))
	return floor.icon(parts)


def M3():
	"""A blue play tile with two round arrows on top."""
	fl = floor.Floor((32, 60))
	W, L, T = 30.0, 30.0, 5.0
	parts = [(fl.cast([(u, v, T + 1) for u in (0, W) for v in (0, L)] + [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + 1.5)]), SHADOW)]
	parts += box(fl, 0, W, 0, L, 0, T, BLUE, BLUE_L, BLUE_R)
	c = W / 2
	for a0, a1 in ((math.radians(20), math.radians(160)), (math.radians(200), math.radians(340))):
		ring = arc_arrow(c, c, 10.5, 3.2, a0, a1)
		parts += outlined(flat(fl, ring, T), solid((255, 255, 255)))
	parts += [(play(fl, c, c, T, 9), solid((255, 255, 255)))]
	return floor.icon(parts)


SKETCHES = [("M1 clapperboard", M1), ("M2 file to file", M2), ("M3 play + arrows", M3)]


def M2b():
	"""M2, bigger: larger, thicker tiles that fill the icon."""
	fl = floor.Floor((44, 60))
	W, L, T, gap = 19.0, 19.0, 6.0, 7.0
	U = 2 * W + gap
	parts = [(fl.cast([(u, v, T) for u in (0, U) for v in (0, L)] + [(u, v, 0) for u in (-1.5, U) for v in (-1.5, L + 1.5)]), SHADOW)]
	parts += card(fl, W + gap, 0, W, L, T, BLUE, BLUE_L, BLUE_R)
	parts += [(play(fl, W + gap + W / 2, L / 2, T, 10), solid((255, 255, 255)))]
	parts += card(fl, 0, 0, W, L, T, ORANGE, (230, 130, 30), (180, 90, 10))
	parts += note(fl, W / 2 - 1.5, L / 2 + 4, T, 9.5)
	# from the film (blue) to the sound (orange)
	a, b = W - 2.5, W + gap + 2.0
	arrow = [(a + b - u, v) for u, v in straight_arrow(a, b, L / 2, 4.4)][::-1]
	parts += outlined(flat(fl, arrow, T), solid((255, 255, 255)))
	return floor.icon(parts)


SKETCHES = [("M2 (round 1)", M2), ("M2b bigger", M2b)]
