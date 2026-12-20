# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Sendan's icon, round 1 (owner, 20 Dec 2026).

Sendan carries a flat tile with an envelope line (docs/design/MAIL.md,
decision 25), drawn after Writan's old tile. Writan now has an icon in
Haiku's perspective (section 10 of ICON-PERSPECTIVE.md); Sendan gets the
same: Haiku's floor axes, light from the upper left, the black line round
it, one shadow on the floor. Haiku's own mail icons (a mailbox) are not
the model (owner).

	E1  an envelope lying on the floor, its flap lines, a blue stamp
	E2  the envelope open, a letter with lines sticking out
	E3  the envelope leaning back, as the Login card
	E4  a paper plane flying over the floor (sending)

	py docs/design/icon-perspective/sendan_sketches.py
"""

import math

import measure_icons as mi
from writan_sketches import (LINE_WIDTH, PAPER, PAPER_DARK, PAPER_SIDE, LINE, Scene,
	band, black, ramp)
from patience_sketches import sheet
from login_sketches import slab
from patience_sketches import own_mask
from gear_sketches import hull

PAPER_RAMP = [(0.0, (255, 255, 255, 255)), (1.0, (0xE6, 0xEC, 0xF4, 255))]
FLAP = [(0.0, (246, 248, 252, 255)), (1.0, (0xD8, 0xE0, 0xEC, 255))]
FOLD = (150, 160, 178, 255)
BLUE = [(0.0, (0x9C, 0xC8, 0xFF, 255)), (1.0, (0x00, 0x6A, 0xD6, 255))]
YELLOW = (255, 203, 0, 255)


def envelope_top(sc, W, L, at, open_flap=False):
	"""Flap lines and stamp on the envelope's top, `at(u, v)` its points."""
	if not open_flap:
		sc.s.poly([at(0, L), at(W, L), at(W / 2, L * 0.42)], ramp(0, 64, FLAP), body=False)
		for a, b in ((at(0, L), at(W / 2, L * 0.42)), (at(W, L), at(W / 2, L * 0.42))):
			sc.s.line(a, b, 0.8, FOLD)
	for a, b in ((at(0, 0), at(W * 0.42, L * 0.5)), (at(W, 0), at(W * 0.58, L * 0.5))):
		sc.s.line(a, b, 0.6, FOLD)
	# the stamp in the far right corner (u small, v large)
	s0, s1 = 2.5, 9.5
	sc.s.poly([at(s0, L - s1), at(s1, L - s1), at(s1, L - s0), at(s0, L - s0)], (255, 255, 255, 255), body=False)
	sc.s.poly([at(s0 + 1, L - s1 + 1), at(s1 - 1, L - s1 + 1), at(s1 - 1, L - s0 - 1), at(s0 + 1, L - s0 - 1)],
		ramp(0, 64, BLUE), body=False)


def finish(sc):
	black(sc, band(sc.s.silhouette, LINE_WIDTH))
	return sc.s.done(wrench=False)


def e1(size, W=42.0, L=28.0, T=2.2):
	sc = Scene(size, (40, 58))
	sc.box_shadow(0, W, 0, L, T + 1)
	sc.box(0, W, 0, L, 0, T, PAPER_RAMP, PAPER_SIDE, PAPER_DARK)
	envelope_top(sc, W, L, lambda u, v: sc.p(W - u, v, T))
	return finish(sc)


def e2(size, W=40.0, L=24.0, T=2.2, front=(40, 60)):
	sc = Scene(size, front)
	sc.box_shadow(0, W, 0, L + 12, T + 2)
	# the open flap, lying flat behind the envelope
	flap_h = 0.6
	sc.face([(0, L, flap_h), (W, L, flap_h), (W / 2, L + 13, flap_h)], FLAP)
	sc.s.line(sc.p(0, L, flap_h), sc.p(W / 2, L + 13, flap_h), 0.7, FOLD)
	sc.s.line(sc.p(W, L, flap_h), sc.p(W / 2, L + 13, flap_h), 0.7, FOLD)
	# the letter, half out of the envelope: low, inside it, so the
	# envelope's back edge stands above it (round 3, owner)
	lw, l0, l1, lh = W - 8, 6, L + 9, (0.9, 1.5)
	sc.box(4, 4 + lw, l0, l1, lh[0], lh[1], PAPER_RAMP, PAPER_SIDE, PAPER_DARK)
	for k in range(3):
		v = L + 6 - k * 3.0
		u1 = 4 + lw - 5 - (k % 2) * 7
		sc.face([(9, v, lh[1]), (u1, v, lh[1]), (u1, v + 1.2, lh[1]), (9, v + 1.2, lh[1])], LINE)
	letter = own_mask(sc, hull([sc.p(u, v, h) for u in (4, 4 + lw) for v in (l0, l1) for h in lh]))
	black(sc, band(letter, LINE_WIDTH))
	# the envelope's front over it, with its own line along the opening
	sc.box(0, W, 0, L, 0, T, PAPER_RAMP, PAPER_SIDE, PAPER_DARK)
	envelope_top(sc, W, L, lambda u, v: sc.p(W - u, v, T), open_flap=True)
	body = own_mask(sc, hull([sc.p(u, v, h) for u in (0, W) for v in (0, L) for h in (0, T)]))
	black(sc, band(body, LINE_WIDTH))
	return finish(sc)


def e3(size, W=40.0, L=27.0, T=2.2):
	sc = Scene(size, (44, 61))
	lean = math.radians(18)

	def at(u, v, h=0.0):
		return sc.p(u, 4 + v * math.sin(lean) + h, v * math.cos(lean))

	sc.shadow([(u, 4 + v * math.sin(lean), v * math.cos(lean)) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, 6)])
	slab(sc, [(0, 0), (W, 0), (W, L), (0, L)], 0, T, PAPER_RAMP, PAPER_SIDE, at=at)
	envelope_top(sc, W, L, lambda u, v: at(W - u, v, T))
	return finish(sc)


def e4(size):
	sc = Scene(size, (40, 56))
	# along u, the nose toward the upper left, wings spread along v
	nose, tail = (36, 12, 14), (2, 12, 16)
	near, far, keel = (4, -2, 17), (4, 26, 17), (6, 12, 10)
	sc.shadow([nose, tail, near, far])
	sc.face([nose, tail, far], FLAP)
	sc.face([nose, keel, tail], PAPER_DARK)
	sc.face([nose, tail, near], PAPER_RAMP)
	sc.s.line(sc.p(*nose), sc.p(*tail), 0.7, FOLD)
	return finish(sc)


SKETCHES = [("E1 envelope", e1), ("E2 open, letter", e2), ("E3 leaning", e3), ("E4 paper plane", e4)]


def main():
	now = mi.parse(mi.load("distro/apps/sendan/Sendan.rdef", None))
	writan = mi.parse(mi.load("distro/apps/writan/Writan.rdef", None))
	sheet([("Sendan (now)", lambda z: mi.render(now, z)), ("Writan", lambda z: mi.render(writan, z))]
		+ SKETCHES, "sendan-round1")


if __name__ == "__main__":
	main()


# --- round 2: E2 fitted ------------------------------------------------------
# The owner chose E2, "but fitting": round 1 ran into the icon's right edge.
# Smaller, so it sits inside the icon like Writan.

E2_FIT = lambda size: e2(size, W=34.0, L=20.0, T=2.2, front=(34, 58))
E2_THICK = lambda size: e2(size, W=34.0, L=20.0, T=3.6, front=(34, 59))


def round2():
	writan = mi.parse(mi.load("distro/apps/writan/Writan.rdef", None))
	sheet([("Writan", lambda z: mi.render(writan, z)), ("E2 round 1", e2), ("E2 fitted", E2_FIT), ("E2 fitted, thicker", E2_THICK)],
		"sendan-e2")


# --- round 3: an open envelope as it looks (owner) ----------------------------
# The pocket's front is the lower half of the cross: a V from the two back
# corners down to the middle. The letter sticks out above that V, and the
# flap stands open behind as a triangle hinged on the back edge.

def e2_open(size, W=34.0, L=18.0, T=3.0, front=(34, 59), notch=0.40, flap=16.0, out=4.0, vline=None, stamp=True):
	sc = Scene(size, front)
	sc.box_shadow(0, W, 0, L + flap, T + 2)
	# the flap, lying open behind the hinge
	sc.face([(0, L, T), (W, L, T), (W / 2, L + flap, T)], FLAP)
	flap_mask = own_mask(sc, [sc.p(0, L, T), sc.p(W, L, T), sc.p(W / 2, L + flap, T)])
	black(sc, band(flap_mask, LINE_WIDTH))
	# the envelope's back, the inside seen over the V
	sc.box(0, W, 0, L, 0, T, PAPER_RAMP, PAPER_SIDE, PAPER_DARK)
	sc.face([(0, 0, T), (W, 0, T), (W, L, T), (0, L, T)], [(0.0, (0xD4, 0xDC, 0xE8, 255)), (1.0, (0xBC, 0xC6, 0xD6, 255))])
	# the letter, standing in the pocket and out over the V
	lh = T + 0.6
	l0, l1 = L * 0.25, L + out
	sc.box(3, W - 3, l0, l1, T, lh, PAPER_RAMP, PAPER_SIDE, PAPER_DARK)
	for k in range(3):
		v = l1 - 3 - k * 2.8
		u1 = W - 8 - (k % 2) * 6
		sc.face([(7, v, lh), (u1, v, lh), (u1, v + 1.1, lh), (7, v + 1.1, lh)], LINE)
	letter = own_mask(sc, hull([sc.p(u, v, h) for u in (3, W - 3) for v in (l0, l1) for h in (T, lh)]))
	black(sc, band(letter, LINE_WIDTH))
	# the pocket's front: the envelope's face with a V cut from the back corners
	pocket = [(0, 0), (W, 0), (W, L), (W / 2, L * notch), (0, L)]
	ph = lh + 0.2
	sc.face([(u, v, ph) for u, v in pocket], PAPER_RAMP)
	for a, b in (((0, 0), (W / 2, L * notch)), ((W, 0), (W / 2, L * notch))):
		sc.s.line(sc.p(a[0], a[1], ph), sc.p(b[0], b[1], ph), 0.6, FOLD)
	if vline is None:
		front_mask = own_mask(sc, [sc.p(u, v, ph) for u, v in pocket])
		black(sc, band(front_mask, LINE_WIDTH))
	else:
		# only the V's opening gets a line, thinner; the outer edge gets
		# the icon's outline at the end
		for a in ((0, L), (W, L)):
			sc.s.line(sc.p(a[0], a[1], ph), sc.p(W / 2, L * notch, ph), vline, (0, 0, 0, 255))
	if not stamp:
		return finish(sc)
	# the stamp on the front, right corner
	at = lambda u, v: sc.p(W - u, v, ph)
	s0, s1 = 2.5, 8.5
	sc.s.poly([at(s0, s0), at(s1, s0), at(s1, s1), at(s0, s1)], (255, 255, 255, 255), body=False)
	sc.s.poly([at(s0 + 1, s0 + 1), at(s1 - 1, s0 + 1), at(s1 - 1, s1 - 1), at(s0 + 1, s1 - 1)], ramp(0, 64, BLUE), body=False)
	return finish(sc)


FIRST = dict(L=20.0, flap=11.0, out=6.0)		# round 3's first sheet


def round3():
	writan = mi.parse(mi.load("distro/apps/writan/Writan.rdef", None))
	sheet([("Writan", lambda z: mi.render(writan, z)),
		("letter out (first)", lambda z: e2_open(z, **FIRST)),
		("letter out, line 1.2", lambda z: e2_open(z, vline=1.2, **FIRST)),
		("letter out, line 0.8", lambda z: e2_open(z, vline=0.8, **FIRST))], "sendan-e2-open")


# The owner: the stamp goes, it belongs on the envelope's other side.
CHOSEN = lambda size: e2_open(size, vline=1.2, stamp=False, **FIRST)


def chosen():
	writan = mi.parse(mi.load("distro/apps/writan/Writan.rdef", None))
	sheet([("Writan", lambda z: mi.render(writan, z)), ("Sendan, chosen", CHOSEN)], "sendan-chosen")
