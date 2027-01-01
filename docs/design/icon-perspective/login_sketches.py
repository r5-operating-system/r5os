# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Login icon, round 1 (owner, 20 Dec 2026): R5's own, in perspective.

Today Login carries Haiku's own Login icon unchanged (the dog with a card,
haiku/src/apps/login/Login.rdef). The owner asked for an R5 icon of its
own, drawn like Writan's, Patience's and Doubles' (ICON-PERSPECTIVE.md,
sections 10, 12 and 13): Haiku's floor axes, light from the upper left, a
round black line of 2.0 units, one flat shadow on the floor straight to
the right. Haiku's open and closed padlocks are already the lock of the
Settings window (R5_ICON_UNLOCKED, R5_ICON_LOCKED), so no padlock here.

	S1  a key lying on the floor: a gold blade, an R5 blue bow
	S2  an R5 sign-in card lying on the floor: a blue band, a portrait
	S3  that card standing, leaning back, the key lying in front of it
	S4  a key ring: two keys and a round R5 blue tag, lying on the floor
	S5  a person in R5 blue standing behind the key

	py docs/design/icon-perspective/login_sketches.py
"""

import math
import pathlib

from PIL import Image, ImageChops, ImageDraw

import measure_icons as mi
from writan_sketches import LINE_WIDTH, REACH, RISE, U, V, Scene, band, black, ramp
from patience_sketches import own_mask, sheet
from gear_sketches import hull

OUT = pathlib.Path(__file__).resolve().parent

GOLD = [(0.0, (255, 236, 170, 255)), (1.0, (206, 150, 40, 255))]
GOLD_SIDE = (170, 120, 30, 255)
BLUE = [(0.0, (0x9C, 0xC8, 0xFF, 255)), (1.0, (0x00, 0x6A, 0xD6, 255))]
BLUE_SIDE = (0x00, 0x4E, 0xA8, 255)
CARD = [(0.0, (255, 255, 255, 255)), (1.0, (0xE6, 0xEC, 0xF4, 255))]
CARD_SIDE = (170, 178, 192, 255)
PORTRAIT = (0x94, 0xA3, 0xB8, 255)
TEXT = (0xB4, 0xBE, 0xCC, 255)


def circle_uv(cu, cv, r, n=40):
	return [(cu + r * math.cos(2 * math.pi * i / n), cv + r * math.sin(2 * math.pi * i / n)) for i in range(n)]


def slab(sc, shape_uv, h0, h1, top, side, at=None):
	"""A flat shape (u, v) lifted from h0 to h1: its side, then its top.
	`at` maps (u, v) to the floor point (default sc.p). Returns its mask."""
	at = at or sc.p
	bottom = [at(u, v, h0) for u, v in shape_uv]
	upper = [at(u, v, h1) for u, v in shape_uv]
	for i in range(len(shape_uv)):
		j = (i + 1) % len(shape_uv)
		sc.s.poly([bottom[i], bottom[j], upper[j], upper[i]], side)
	ys = [y for _, y in upper]
	sc.s.poly(upper, ramp(min(ys), max(ys), top) if isinstance(top, list) else top)
	return own_mask(sc, hull(bottom + upper))


def key_shape(u0, v0, scale=1.0):
	"""A key lying along v: (bow circle, blade polygon) in floor units."""
	s = scale
	bow = (u0, v0 + 9 * s, 9 * s)
	blade = [(u0 - 2.6 * s, v0 + 16 * s), (u0 + 2.6 * s, v0 + 16 * s), (u0 + 2.6 * s, v0 + 44 * s),
		(u0 - 8 * s, v0 + 44 * s), (u0 - 8 * s, v0 + 40 * s), (u0 - 5 * s, v0 + 40 * s),
		(u0 - 5 * s, v0 + 37 * s), (u0 - 8 * s, v0 + 37 * s), (u0 - 8 * s, v0 + 33 * s),
		(u0 - 2.6 * s, v0 + 33 * s)]
	return bow, blade


def draw_key(sc, u0, v0, h=0.0, scale=1.0, thick=2.2):
	bow, blade = key_shape(u0, v0, scale)
	masks = [slab(sc, blade, h, h + thick, GOLD, GOLD_SIDE)]
	cu, cv, r = bow
	masks.append(slab(sc, circle_uv(cu, cv, r), h, h + thick, BLUE, BLUE_SIDE))
	# the hole of the bow: the floor seen through it, as a dark recess
	sc.s.poly([sc.p(u, v, h + thick) for u, v in circle_uv(cu, cv - 3.2 * scale, 2.6 * scale)],
		(0x0B, 0x2A, 0x55, 255), body=False)
	return masks


def key_shadow(sc, u0, v0, scale, h, thick):
	bow, blade = key_shape(u0, v0, scale)
	cu, cv, r = bow
	pts = circle_uv(cu, cv, r, 16) + blade
	sc.shadow([(u, v, z) for u, v in pts for z in (h, h + thick)])


def finish(sc, parts=()):
	for mask in parts:
		black(sc, band(mask, LINE_WIDTH))
	black(sc, band(sc.s.silhouette, LINE_WIDTH))
	return sc.s.done(wrench=False)


def card_face(sc, corners_xy, w, l, at):
	"""The card's print: a blue band at the far end, a portrait, lines."""
	def q(u0, v0, u1, v1):
		return [at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1)]
	sc.s.poly(q(0, l * 0.78, w, l), ramp(0, 64, BLUE), body=False)
	sc.s.poly([at(w * 0.62 + 5 * math.cos(t), l * 0.48 + 5 * math.sin(t))
		for t in [2 * math.pi * i / 32 for i in range(32)]], PORTRAIT, body=False)
	sc.s.poly([at(w * 0.62 + 7.5 * math.cos(t), l * 0.27 + 6.5 * math.sin(t))
		for t in [math.pi * i / 16 for i in range(17)]], PORTRAIT, body=False)
	for k, frac in enumerate((0.62, 0.42, 0.22)):
		uu = w * 0.22 - k * 0.0
		sc.s.poly(q(w * 0.14, l * (frac - 0.03), w * 0.30, l * (frac + 0.12)), TEXT, body=False) if False else None
	for k, uu in enumerate((w * 0.30, w * 0.18)):
		sc.s.poly(q(uu - 1, l * 0.14, uu + 1, l * (0.66 if k == 0 else 0.54)), TEXT, body=False)


# --- the directions -----------------------------------------------------------

def s1(size):
	sc = Scene(size, (27, 61))
	key_shadow(sc, 16, 0, 1.3, 0, 2.8)
	masks = draw_key(sc, 16, 0, scale=1.3, thick=2.8)
	return finish(sc, masks)


def s2(size):
	sc = Scene(size, (33, 61))
	W, L, T = 30.0, 42.0, 1.4
	sc.box_shadow(0, W, 0, L, T + 1)
	sc.box(0, W, 0, L, 0, T, CARD, (214, 220, 230, 255), CARD_SIDE)
	card_face(sc, None, W, L, lambda u, v: sc.p(u, v, T))
	return finish(sc)


def s3(size):
	sc = Scene(size, (33, 61))
	W, L, T = 24.0, 30.0, 1.4
	lean = math.radians(18)			# the card leans back from upright

	def card_at(u, v):			# u across the card, v up the card
		return (u, 6 + v * math.sin(lean), v * math.cos(lean))

	def at(u, v, h=0.0):
		cu, cv, ch = card_at(u, v)
		return sc.p(cu, cv + h, ch)

	sc.shadow([(u, 6 + v * math.sin(lean), v * math.cos(lean)) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, 8)])
	key_shadow(sc, 22, -10, 0.62, 0, 1.6)
	card = slab(sc, [(0, 0), (W, 0), (W, L), (0, L)], 0, T, CARD, CARD_SIDE,
		at=lambda u, v, h: at(u, v, h))
	card_face(sc, None, W, L, lambda u, v: at(u, v, T))
	keys = draw_key(sc, 22, -10, scale=0.62, thick=1.6)
	return finish(sc, [card] + keys)


def s4(size):
	sc = Scene(size, (37, 60))
	# the ring
	ring_c = (20, 24)
	key_shadow(sc, 9, 2, 0.75, 0, 1.8)
	key_shadow(sc, 28, 20, 0.75, 0, 1.8)
	sc.shadow([(ring_c[0] + 11 * math.cos(t), ring_c[1] + 11 * math.sin(t), 2.5)
		for t in [2 * math.pi * i / 16 for i in range(16)]])
	masks = []
	masks += draw_key(sc, 28, 20, scale=0.75, thick=1.8)
	tag = slab(sc, circle_uv(28, 6, 8), 0, 1.8, BLUE, BLUE_SIDE)
	masks.append(tag)
	masks += draw_key(sc, 9, 2, scale=0.75, thick=1.8)
	ring = [sc.p(u, v, 2.0) for u, v in circle_uv(*ring_c, 10.5, 48)]
	for a, b in zip(ring, ring[1:] + ring[:1]):
		sc.s.line(a, b, 1.6, (150, 158, 172, 255))
	return finish(sc, masks)


def s5(size):
	sc = Scene(size, (37, 60))
	# the person: a body (a box with a round top) and a head, standing at the back
	bu, bv = 6, 16
	sc.shadow([(u, v, h) for u in (bu, bu + 16) for v in (bv, bv + 10) for h in (0, 28)])
	key_shadow(sc, 30, -6, 0.62, 0, 1.6)
	body = [sc.p(bu, bv, 0), sc.p(bu + 16, bv, 0), sc.p(bu + 16, bv, 17), sc.p(bu, bv, 17)]
	side = [sc.p(bu, bv, 0), sc.p(bu, bv + 10, 0), sc.p(bu, bv + 10, 17), sc.p(bu, bv, 17)]
	sc.s.poly(side, BLUE_SIDE)
	sc.s.poly(body, ramp(0, 64, BLUE))
	# shoulders: a half disc on top of the front
	top = sc.p(bu + 8, bv, 17)
	sc.s.ellipse(top, 8.6, 5, ramp(0, 64, BLUE), slope=-0.5)
	head = sc.p(bu + 8, bv + 5, 27)
	sc.s.ellipse(head, 6.2, 6.2, ramp(head[1] - 6, head[1] + 6,
		[(0.0, (255, 240, 225, 255)), (1.0, (214, 180, 150, 255))]))
	person = sc.s.silhouette.copy()
	keys = draw_key(sc, 30, -6, scale=0.62, thick=1.6)
	return finish(sc, keys)


SKETCHES = [("S1 key", s1), ("S2 sign-in card", s2), ("S3 card + key", s3),
	("S4 key ring", s4), ("S5 person + key", s5)]


def main():
	now = mi.parse(mi.load("distro/login/Login.rdef", None))
	disk = mi.parse(mi.load("haiku/src/kits/tracker/TrackerIcons.rdef",
		"3, \"BEOS:L:application/x-vnd.Be-volume\""))
	sheet([("Login now (Haiku)", lambda z: mi.render(now, z)), ("Haiku hard disk", lambda z: mi.render(disk, z))]
		+ SKETCHES, "login-round1")



# --- round 2: Haiku's padlock with the sign-in card ---------------------------
# The owner liked none of round 1 and asked for the padlock R5 already uses
# (Haiku's Action_Login, open, and Action_Logout, closed; MIT,
# distro/icons/lock_icons.inc) together with the sign-in card. The padlock
# is Haiku's drawing, scaled and placed; the card is round 1's.

import re as _re


def _lock(name):
	text = (mi.ROOT / "distro" / "icons" / "lock_icons.inc").read_text(encoding="utf-8")
	block = text[text.index(name):]
	block = block[block.index("{") + 1:block.index("};")]
	return mi.parse(bytes(int(x, 16) for x in _re.findall(r"0x([0-9a-f]{2})", block)))


OPEN, CLOSED = _lock("kUnlockedIcon"), _lock("kLockedIcon")


def lying_card(sc, W=30.0, L=42.0, T=1.4):
	sc.box_shadow(0, W, 0, L, T + 1)
	sc.box(0, W, 0, L, 0, T, CARD, (214, 220, 230, 255), CARD_SIDE)
	card_face(sc, None, W, L, lambda u, v: sc.p(u, v, T))


def standing_card(sc, W=24.0, L=30.0, T=1.4):
	lean = math.radians(18)

	def at(u, v, h=0.0):
		return sc.p(u, 6 + v * math.sin(lean) + h, v * math.cos(lean))

	sc.shadow([(u, 6 + v * math.sin(lean), v * math.cos(lean)) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, 8)])
	slab(sc, [(0, 0), (W, 0), (W, L), (0, L)], 0, T, CARD, CARD_SIDE, at=at)
	card_face(sc, None, W, L, lambda u, v: at(u, v, T))


def with_lock(card, front, lock, scale, at):
	"""The card scene, then Haiku's padlock at `scale` of the icon, its top
	left at `at` (64 grid)."""
	def draw(size):
		sc = Scene(size, front)
		card(sc)
		img = finish(sc)
		z = max(1, round(size * scale))
		img.alpha_composite(mi.render(lock, z), (round(at[0] * size / 64), round(at[1] * size / 64)))
		return img
	return draw


ROUND2 = [
	("C1 card, closed lock", with_lock(lying_card, (30, 55), CLOSED, 0.55, (30, 26))),
	("C2 card, open lock", with_lock(lying_card, (30, 55), OPEN, 0.55, (30, 24))),
	("C3 standing, closed", with_lock(standing_card, (28, 56), CLOSED, 0.55, (30, 27))),
	("C4 standing, open", with_lock(standing_card, (28, 56), OPEN, 0.55, (30, 25))),
]


def round2():
	sheet([("Open lock (R5 now)", lambda z: mi.render(OPEN, z)),
		("Closed lock (R5 now)", lambda z: mi.render(CLOSED, z))] + ROUND2, "login-round2")


if __name__ == "__main__":
	main()
	round2()
