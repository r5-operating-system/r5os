# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Appsolutely toolbar icons, round 1 (owner, 20 Dec 2026): "Installed" as
a closed package box in HaikuDepot's style, and options for "Discover"
other than HaikuDepot's blue star. Real HVIF with floor_icon.py on Haiku's
floor axes; one black outline, a cast shadow. Read at 20 to 32 px.

Chosen (owner, 20 Dec 2026): I1 for "Installed" and I2 as Appsolutely's
program icon; Discover is Haiku's Magnify loupe. I1() and I2() return the
bytes of icons/hvif/appsolutely-installed.hvif and appsolutely.hvif."""
import math
import old4_sketches as o
from old4_sketches import floor, solid, linear, BLACK, SHADOW, box, cylinder, circle

CARD_TOP = ((240, 204, 150), (206, 158, 98))
CARD_L, CARD_R = (214, 160, 98), (166, 114, 62)
TAPE = ((252, 240, 214), (236, 214, 172))
TAPE_L, TAPE_R = (236, 206, 156), (196, 160, 110)
INSIDE = ((120, 80, 40), (80, 52, 24))
GREEN = ((150, 230, 90), (60, 170, 20))
YELLOW = ((255, 240, 120), (255, 180, 0))
BLUE = ((0x9C, 0xC8, 0xFF), (0x00, 0x6A, 0xD6))
RED = ((255, 110, 100), (200, 20, 20))


def outlined(poly, fill):
	return [(floor.grow(poly, floor.OUTLINE), BLACK), (poly, fill)]


def closed_box(fl, W, L, H):
	parts = [(fl.cast([(u, v, H) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + 1.5)]), SHADOW)]
	parts += box(fl, 0, W, 0, L, 0, H, CARD_TOP, CARD_L, CARD_R)
	# the flaps meet along v; tape over the seam and down the front face
	a, b = W / 2 - 3.2, W / 2 + 3.2
	top = fl.face([(a, 0, H), (b, 0, H), (b, L, H), (a, L, H)])
	parts.append((top, linear(top, *TAPE)))
	parts.append((fl.face([(a, 0, H), (b, 0, H), (b, 0, H - 8), (a, 0, H - 8)]), solid(TAPE_R)))
	parts.append((fl.face([(W / 2 - 0.35, 0, H), (W / 2 + 0.35, 0, H), (W / 2 + 0.35, L, H), (W / 2 - 0.35, L, H)]), solid((170, 120, 70))))
	# the flap edges on the top, left and right of the tape
	for u in (0.9, W - 0.9):
		pass
	return parts


def I1():
	"""A closed package box, taped."""
	fl = floor.Floor((36, 60))
	return floor.icon(closed_box(fl, 26.0, 26.0, 20.0))


def check_badge(cx, cy, r):
	ring = circle(cx, cy, r, 40)
	parts = outlined(ring, linear(ring, *GREEN))
	s = r / 10
	tick = [(cx - 5.2 * s, cy + 0.2 * s), (cx - 2.4 * s, cy - 2.6 * s), (cx - 0.6 * s, cy - 0.8 * s),
		(cx + 4.4 * s, cy - 5.8 * s), (cx + 7.0 * s, cy - 3.0 * s), (cx - 0.6 * s, cy + 4.6 * s)]
	tick = [(x, y + 0.6 * s) for x, y in tick]
	parts.append((tick, solid((255, 255, 255))))
	return parts


def I2():
	"""The closed box with HaikuDepot's green installed check."""
	fl = floor.Floor((32, 58))
	parts = closed_box(fl, 24.0, 24.0, 18.0)
	return floor.icon(parts + check_badge(47, 47, 11))


def D1():
	"""A compass lying on the floor, the red needle pointing back."""
	fl = floor.Floor((31, 39))
	cu = cv = 0.0
	R, T = 21.0, 4.0
	ring = circle(cu, cv, R, 48)
	parts = [(fl.cast([(u, v, T) for u, v in ring] + [(u, v, 0) for u, v in ring]), SHADOW)]
	parts += cylinder(fl, cu, cv, R, 0, T, ((236, 240, 246), (150, 160, 174)), ((120, 128, 142), (70, 76, 88)))
	dial = [fl.p(u, v, T) for u, v in circle(cu, cv, R - 3.2, 48)]
	parts.append((dial, linear(dial, (255, 255, 255), (214, 226, 240))))
	# ticks at the four directions
	for k in range(4):
		a = math.pi / 4 + k * math.pi / 2
		c, s = math.cos(a), math.sin(a)
		n, w = (-s, c), 0.8
		r0, r1 = R - 3.2, R - 7
		q = [(c * r0 + n[0] * w, s * r0 + n[1] * w), (c * r1 + n[0] * w, s * r1 + n[1] * w),
			(c * r1 - n[0] * w, s * r1 - n[1] * w), (c * r0 - n[0] * w, s * r0 - n[1] * w)]
		parts.append(([fl.p(u, v, T) for u, v in q], solid((60, 70, 90))))
	# the needle: along (1, 1), which the floor draws straight up
	d = (1 / math.sqrt(2), 1 / math.sqrt(2))
	n = (1 / math.sqrt(2), -1 / math.sqrt(2))
	N, Wn = R - 5, 3.8
	tip = lambda t, w: fl.p(d[0] * t + n[0] * w, d[1] * t + n[1] * w, T + 0.3)
	parts.append(([tip(N, 0), tip(0, Wn), tip(0, -Wn)], linear([tip(N, 0), tip(0, 0)], *RED)))
	parts.append(([tip(-N, 0), tip(0, -Wn), tip(0, Wn)], linear([tip(-N, 0), tip(0, 0)], (110, 120, 140), (40, 46, 56))))
	pin = [fl.p(u, v, T + 0.4) for u, v in circle(0, 0, 1.6, 16)]
	parts.append((pin, solid((240, 244, 250))))
	return floor.icon(parts)


def D2():
	"""A small shop with a striped awning and a lit window."""
	fl = floor.Floor((37, 60))
	W, D, H = 30.0, 16.0, 26.0
	ov, oh = 6.0, 6.0  # the awning reaches out and down
	parts = [(fl.cast([(u, v, H) for u in (0, W) for v in (0, D)] + [(u, -ov, H - oh) for u in (0, W)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, D + 1.5)]), SHADOW)]
	aw = [(u, v, h) for u in (-1, W + 1) for v, h in ((0, H - 1), (-ov, H - oh - 1))]
	pts = [fl.p(*q) for q in aw] + [fl.p(u, v, h) for u in (0, W) for v in (0, D) for h in (0, H)]
	parts.append((floor.grow(floor.hull(pts), floor.OUTLINE), BLACK))
	f_left, f_right, f_top = fl.box(0, W, 0, D, 0, H)
	parts += [(f_left, solid((226, 232, 242))), (f_right, solid((176, 184, 198))), (f_top, linear(f_top, (150, 160, 176), (110, 118, 132)))]
	win = fl.face([(W - 4, 0, 4), (4, 0, 4), (4, 0, H - 9), (W - 4, 0, H - 9)])
	parts.append((floor.grow(win, 0.9), solid((60, 66, 80))))
	parts.append((win, linear(fl.face([(W / 2, 0, H - 9), (W / 2, 0, 4)]), (255, 246, 190), (255, 196, 70))))
	# a door at the right of the window? no: two app boxes in the window
	for u0, col in ((W - 9, BLUE), (12, ((150, 230, 120), (40, 160, 60)))):
		q = fl.face([(u0, 0, 4), (u0 - 6, 0, 4), (u0 - 6, 0, 10), (u0, 0, 10)])
		parts.append((q, linear(q, *col)))
	n = 6
	for k in range(n):
		u0, u1 = -1 + (W + 2) * k / n, -1 + (W + 2) * (k + 1) / n
		q = [fl.p(u0, 0, H - 1), fl.p(u1, 0, H - 1), fl.p(u1, -ov, H - oh - 1), fl.p(u0, -ov, H - oh - 1)]
		parts.append((q, solid((230, 40, 40)) if k % 2 == 0 else solid((250, 250, 250))))
	return floor.icon(parts)


def sparkle(cx, cy, R, r=None):
	r = r or R * 0.3
	pts = []
	for k in range(8):
		a = -math.pi / 2 + k * math.pi / 4
		rr = R if k % 2 == 0 else r
		pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
	return pts


def D3():
	"""HaikuDepot's open box, a yellow spark rising out of it."""
	fl = floor.Floor((32, 61))
	W, L, H, f = 21.0, 21.0, 16.0, 8.0
	fu, fh = 0.55 * f, 0.8 * f
	flaps_back = [[(W, 0, H), (W, L, H), (W + fu, L, H + fh), (W + fu, 0, H + fh)],
		[(0, L, H), (W, L, H), (W, L + fu, H + fh), (0, L + fu, H + fh)]]
	flaps_front = [[(0, 0, H), (0, L, H), (-fu, L, H + fh), (-fu, 0, H + fh)],
		[(0, 0, H), (W, 0, H), (W, -fu, H + fh), (0, -fu, H + fh)]]
	allp = [q for fl_ in flaps_back + flaps_front for q in fl_] + [(u, v, 0) for u in (0, W) for v in (0, L)]
	parts = [(fl.cast(allp + [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + 1.5)]), SHADOW)]
	for fp, c in zip(flaps_back, (CARD_R, CARD_L)):
		parts += outlined(fl.face(fp), solid(c))
	parts.append((fl.box_outline(0, W, 0, L, 0, H), BLACK))
	top = fl.face([(0, 0, H), (W, 0, H), (W, L, H), (0, L, H)])
	parts.append((top, linear(top, *INSIDE)))
	f_left, f_right, _ = fl.box(0, W, 0, L, 0, H)
	parts += [(f_left, solid(CARD_L)), (f_right, solid(CARD_R))]
	for fp, c in zip(flaps_front, ((232, 186, 126), (196, 144, 86))):
		parts += outlined(fl.face(fp), solid(c))
	cx, cy = fl.p(W / 2, L / 2, H)
	big = sparkle(cx, cy - 11, 12)
	small = sparkle(cx + 13, cy - 20, 5)
	return floor.icon(parts + outlined(big, linear(big, *YELLOW)) + outlined(small, linear(small, *YELLOW)))


SKETCHES = [("I1 closed box", I1), ("I2 box + check", I2),
	("D1 compass", D1), ("D2 lit shop", D2), ("D3 spark from box", D3)]


GLASS = ((226, 242, 255), (130, 186, 240))
METAL = ((236, 240, 246), (150, 160, 174))
HANDLE = ((90, 96, 110), (30, 34, 42))


def D4():
	"""A magnifying glass standing on its handle: a metal ring facing the
	front, light blue glass, a dark handle down to the floor."""
	fl = floor.Floor((43, 59))
	cu, hc, R, rw, d = 22.0, 28.5, 13.5, 3.8, 3.0
	ring = lambda r, v: [fl.p(cu + r * math.cos(t), v, hc + r * math.sin(t)) for t in (i * math.pi / 24 for i in range(48))]
	# the handle: from the ring at -45 degrees (towards smaller u) to the floor
	a = math.radians(-130)
	c, s = math.cos(a), math.sin(a)
	h0 = (cu + (R + 1) * c, hc + (R + 1) * s)
	L = 22.0
	h1 = (h0[0] + L * c, h0[1] + L * s)
	n = (-s, c)
	hw = 2.8
	bar = lambda v: [fl.p(h0[0] + n[0] * hw, v, h0[1] + n[1] * hw), fl.p(h1[0] + n[0] * hw, v, h1[1] + n[1] * hw),
		fl.p(h1[0] - n[0] * hw, v, h1[1] - n[1] * hw), fl.p(h0[0] - n[0] * hw, v, h0[1] - n[1] * hw)]
	shadow_pts = [(cu + R * math.cos(t), v, hc + R * math.sin(t)) for t in (i * math.pi / 12 for i in range(24)) for v in (0, d)]
	shadow_pts += [(x, v, max(h, 0)) for x, h in (h0, h1) for v in (0, d)]
	parts = [(fl.cast(shadow_pts), SHADOW)]
	hb = floor.hull(bar(0) + bar(d))
	parts += outlined(hb, linear(hb, *HANDLE))
	body = floor.hull(ring(R, 0) + ring(R, d))
	parts += outlined(body, linear(body, *METAL))
	front = ring(R, 0)
	parts.append((front, linear(front, (250, 252, 255), (170, 180, 196))))
	glass = ring(R - rw, 0)
	parts.append((floor.grow(glass, 0.7), solid((90, 100, 118))))
	parts.append((glass, linear(glass, *GLASS)))
	shine = [fl.p(cu + (R - rw - 2.5) * math.cos(t), 0, hc + (R - rw - 2.5) * math.sin(t)) for t in (math.radians(100 + i * 5) for i in range(11))]
	shine += [fl.p(cu + (R - rw - 5) * math.cos(t), 0, hc + (R - rw - 5) * math.sin(t)) for t in (math.radians(150 - i * 5) for i in range(11))]
	parts.append((shine, solid((255, 255, 255))))
	return floor.icon(parts)


SKETCHES = [("Installed", I1), ("Appsolutely app", I2)]
