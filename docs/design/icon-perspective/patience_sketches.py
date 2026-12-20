# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Patience icon, round 1 (owner, 20 Dec 2026): directions in perspective.

Today's icon (scripts/generate-patience-cards.py) is an R5 card back
behind a face with a heart, both seen flat from the front, without the
Haiku outline. The owner asked for something in perspective. All of these
are drawn as Writan's (ICON-PERSPECTIVE.md, section 10): Haiku's floor
axes, light from the upper left, a round black line of 2.0 units, one flat
shadow on the floor straight to the right. The colours are today's icon's:
the R5 blue back (#3898FF to #006AD6) and the red heart (#E5484D).

	P1  two cards lying on the floor, fanned: the back under the ace
	P2  a deck lying on the floor, the ace of hearts lying across it
	P3  three cards standing up in a fan, the ace of hearts in front
	P4  a Klondike column: cards lying on the floor overlapping, the ace on top
	P5  a deck standing on its edge, the ace of hearts leaning against it

	py docs/design/icon-perspective/patience_sketches.py

Round 2 makes P2 bigger and gives the top card its own line; the owner
chose P2b (20 Dec 2026).
"""

import math
import pathlib

from PIL import Image, ImageChops, ImageDraw

import measure_icons as mi
from settings_sketches import SS
from writan_sketches import LINE_WIDTH, REACH, RISE, U, V, Scene, band, black, ramp
from gear_sketches import hull

OUT = pathlib.Path(__file__).resolve().parent
ROOT = OUT.parents[2]

BACK = [(0.0, (0x38, 0x98, 0xFF)), (1.0, (0x00, 0x6A, 0xD6))]
FACE = [(0.0, (0xFF, 0xFF, 0xFF)), (1.0, (0xE6, 0xEC, 0xF4))]
EDGE = (214, 220, 230, 255)
EDGE_DARK = (170, 178, 192, 255)
HEART = (0xE5, 0x48, 0x4D, 255)
BACK_LINE = (255, 255, 255, 170)
CARD_W, CARD_L = 22.0, 32.0			# a card, in floor units


def heart_uv(cu, cv, size, turn=0.0):
	"""A heart in the card's own plane, point toward -v (toward the
	viewer when the card lies with its long side along v)."""
	pts = []
	for i in range(40):
		t = 2 * math.pi * i / 40
		x = 16 * math.sin(t) ** 3
		y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
		x, y = x / 34 * size, y / 34 * size
		c, s = math.cos(turn), math.sin(turn)
		pts.append((cu + x * c - y * s, cv + x * s + y * c))
	return pts


def rect_uv(cu, cv, w, l, turn):
	"""Corners of a card centred on (cu, cv), w across u, l along v, turned
	by `turn` radians in the floor plane."""
	c, s = math.cos(turn), math.sin(turn)
	out = []
	for du, dv in ((-w / 2, -l / 2), (w / 2, -l / 2), (w / 2, l / 2), (-w / 2, l / 2)):
		out.append((cu + du * c - dv * s, cv + du * s + dv * c))
	return out


def inset(corners, by):
	cu = sum(u for u, _ in corners) / 4
	cv = sum(v for _, v in corners) / 4
	return [(cu + (u - cu) * (1 - by), cv + (v - cv) * (1 - by)) for u, v in corners]


def own_mask(sc, points):
	mask = Image.new("L", sc.s.silhouette.size, 0)
	ImageDraw.Draw(mask).polygon(sc.s.pts(points), fill=255)
	return mask


def lying_card(sc, cu, cv, h, turn, face_up, thick=0.9, w=None, l=None):
	"""A card lying flat at height h; returns its top's mask."""
	corners = rect_uv(cu, cv, w or CARD_W, l or CARD_L, turn)
	top = [sc.p(u, v, h + thick) for u, v in corners]
	bottom = [sc.p(u, v, h) for u, v in corners]
	sc.s.poly(hull(top + bottom), EDGE_DARK)
	ys = [y for _, y in top]
	sc.s.poly(top, ramp(min(ys), max(ys), FACE if face_up else BACK))
	# the whole card, also where it lies over the deck, so its own line
	# runs round it (round 2: the owner asked for it)
	mask = own_mask(sc, hull(top + bottom))
	if face_up:
		sc.s.poly([sc.p(u, v, h + thick) for u, v in heart_uv(cu, cv, 13 * (w or CARD_W) / CARD_W, turn)], HEART, body=False)
		corner_heart(sc, corners, h + thick, turn)
	else:
		inner = inset(corners, 0.16)
		pts = [sc.p(u, v, h + thick) for u, v in inner]
		for a, b in zip(pts, pts[1:] + pts[:1]):
			sc.s.line(a, b, 0.7, BACK_LINE)
	return mask


def corner_heart(sc, corners, h, turn):
	"""A small heart and an A near the card's far corner."""
	(u0, v0), (u1, v1), (u2, v2), (u3, v3) = corners
	# the corner at index 2 is the far one (largest v)
	cu = u2 + (u0 - u2) * 0.16
	cv = v2 + (v0 - v2) * 0.12
	sc.s.poly([sc.p(u, v, h) for u, v in heart_uv(cu, cv, 4.2, turn)], HEART, body=False)


def finish(sc, parts=()):
	for mask in parts:
		black(sc, band(mask, LINE_WIDTH))
	black(sc, band(sc.s.silhouette, LINE_WIDTH))
	return sc.s.done(wrench=False)


def cast_cards(sc, cards, h):
	"""The shadow of cards lying at height up to h: their corners, cast."""
	pts = []
	for cu, cv, turn in cards:
		for u, v in rect_uv(cu, cv, CARD_W, CARD_L, turn):
			x, y = sc.p(u, v, 0)
			pts += [(x, y), (x + h * REACH, y - h * RISE)]
	sc.s.shadow(hull(pts))


# --- the directions ---------------------------------------------------------

def p1_fan_floor(size):
	sc = Scene(size, (30, 62))
	cards = [(15, 20, -0.35), (17, 22, 0.25)]
	cast_cards(sc, cards, 2)
	lying_card(sc, *cards[0][:2], 0, cards[0][2], face_up=False)
	top = lying_card(sc, *cards[1][:2], 0.9, cards[1][2], face_up=True)
	return finish(sc, [top])


def p2_deck(size):
	sc = Scene(size, (32, 62))
	D = 7.0
	sc.box_shadow(0, CARD_W, 0, CARD_L, D + 1)
	# the deck: a box with the back on top and page lines on its sides
	sc.box(0, CARD_W, 0, CARD_L, 0, D, BACK, (214, 220, 230, 255), (170, 178, 192, 255))
	for k in range(1, int(D)):
		sc.face([(0, 0, k), (CARD_W, 0, k), (CARD_W, 0, k + 0.3), (0, 0, k + 0.3)], EDGE_DARK)
		sc.face([(0, 0, k), (0, CARD_L, k), (0, CARD_L, k + 0.3), (0, 0, k + 0.3)], (140, 146, 158, 255))
	inner = [(3, 3), (CARD_W - 3, 3), (CARD_W - 3, CARD_L - 3), (3, CARD_L - 3)]
	pts = [sc.p(u, v, D) for u, v in inner]
	for a, b in zip(pts, pts[1:] + pts[:1]):
		sc.s.line(a, b, 0.7, BACK_LINE)
	# the ace lies across the deck, half over its front edge
	top = lying_card(sc, 6, 10, D, 0.55, face_up=True)
	return finish(sc, [top])


def standing_card(sc, pivot, angle, depth, face_up, w=CARD_W * 0.95, l=CARD_L * 0.95):
	"""A card standing in the left floor plane (u across, h up), turned by
	`angle` around its bottom middle `pivot` (u), `depth` along v."""
	c, s = math.cos(angle), math.sin(angle)

	def at(du, dh):
		return sc.p(pivot + du * c - dh * s, depth, du * s + dh * c)

	corners = [at(-w / 2, 0), at(w / 2, 0), at(w / 2, l), at(-w / 2, l)]
	edge = [(x + 0.9 * V[0], y + 0.9 * V[1]) for x, y in corners]
	sc.s.poly(hull(corners + edge), EDGE_DARK)
	before = sc.s.silhouette.copy()
	ys = [y for _, y in corners]
	sc.s.poly(corners, ramp(min(ys), max(ys), FACE if face_up else BACK))
	mask = ImageChops.subtract(sc.s.silhouette, before)
	if face_up:
		hp = []
		for i in range(40):
			t = 2 * math.pi * i / 40
			x = 16 * math.sin(t) ** 3 / 34 * 12
			y = (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)) / 34 * 12
			hp.append(at(x, l / 2 + y))
		sc.s.poly(hp, HEART, body=False)
	else:
		inner = [at(-w / 2 + 3, 3), at(w / 2 - 3, 3), at(w / 2 - 3, l - 3), at(-w / 2 + 3, l - 3)]
		for a, b in zip(inner, inner[1:] + inner[:1]):
			sc.s.line(a, b, 0.7, BACK_LINE)
	return mask, corners


def p3_fan_up(size):
	sc = Scene(size, (40, 60))
	cards = [(16, 0.42, 6, False), (16, 0.12, 3, False), (16, -0.2, 0, True)]
	pts = []
	for pivot, angle, depth, _ in cards:
		c, s = math.cos(angle), math.sin(angle)
		for du, dh in ((-10.5, 0), (10.5, 0), (10.5, 30), (-10.5, 30)):
			u, h = pivot + du * c - dh * s, du * s + dh * c
			x, y = sc.p(u, depth, 0)
			pts += [(x, y), (x + h * REACH, y - h * RISE)]
	sc.s.shadow(hull(pts))
	masks = []
	for pivot, angle, depth, up in cards:
		mask, _ = standing_card(sc, pivot, angle, depth, up)
		masks.append(mask)
	return finish(sc, masks[1:])


def p4_column(size):
	sc = Scene(size, (30, 62))
	cards = [(13, 34 - 8 * i, 0.0) for i in range(3)]
	cast_cards(sc, cards, 3)
	masks = []
	for i, (cu, cv, turn) in enumerate(cards):
		masks.append(lying_card(sc, cu, cv, i * 0.9, turn, face_up=(i == 2)))
	return finish(sc, masks[1:])


def p5_lean(size):
	sc = Scene(size, (36, 61))
	D = 6.0
	W, L = CARD_W * 0.95, CARD_L * 0.95
	# the deck lies on the floor, the ace stands leaning on its back edge
	sc.shadow([(u, v, h) for u in (0, W) for v in (0, L) for h in (0, D)]
		+ [(2, 2, 26), (W - 2, 2, 26)])
	sc.box(0, W, 0, L, 0, D, BACK, (214, 220, 230, 255), (170, 178, 192, 255))
	for k in range(1, int(D)):
		sc.face([(0, 0, k), (W, 0, k), (W, 0, k + 0.3), (0, 0, k + 0.3)], EDGE_DARK)
		sc.face([(0, 0, k), (0, L, k), (0, L, k + 0.3), (0, 0, k + 0.3)], (140, 146, 158, 255))
	inner = [(3, 3), (W - 3, 3), (W - 3, L - 3), (3, L - 3)]
	pts = [sc.p(u, v, D) for u, v in inner]
	for a, b in zip(pts, pts[1:] + pts[:1]):
		sc.s.line(a, b, 0.7, BACK_LINE)
	mask, _ = standing_card(sc, W / 2, 0.0, L * 0.55, True)
	return finish(sc, [mask])


CARD_LIFT = 3.0		# how high the ace's shadow is cast from: a card lies
			# flat, so a true 0.9 would hide it (round 3, the owner)


def deck_with_ace(W, L, D, front, ace_at, ace_turn, scale_ace=1.0, ace_shadow=False):
	def draw(size):
		sc = Scene(size, front)
		ace = rect_uv(ace_at[0], ace_at[1], W * scale_ace, L * scale_ace, ace_turn)
		if ace_shadow:
			# the floor shadow takes in the ace where it lies over the edge
			sc.shadow([(u, v, h) for u in (0, W) for v in (0, L) for h in (0, D + 1)]
				+ [(u, v, h) for u in (-1.5, W) for v in (-1.5, L + 1.5) for h in (0,)]
				+ [(u, v, D + CARD_LIFT) for u, v in ace])
		else:
			sc.box_shadow(0, W, 0, L, D + 1)
		sc.box(0, W, 0, L, 0, D, BACK, (214, 220, 230, 255), (170, 178, 192, 255))
		for k in range(1, int(D)):
			sc.face([(0, 0, k), (W, 0, k), (W, 0, k + 0.3), (0, 0, k + 0.3)], EDGE_DARK)
			sc.face([(0, 0, k), (0, L, k), (0, L, k + 0.3), (0, 0, k + 0.3)], (140, 146, 158, 255))
		inner = [(3, 3), (W - 3, 3), (W - 3, L - 3), (3, L - 3)]
		pts = [sc.p(u, v, D) for u, v in inner]
		for a, b in zip(pts, pts[1:] + pts[:1]):
			sc.s.line(a, b, 0.7, BACK_LINE)
		if ace_shadow:
			# the ace's shadow on the deck: cast straight to the right, kept
			# to the deck's top
			deck_top = own_mask(sc, [sc.p(u, v, D) for u, v in ((0, 0), (W, 0), (W, L), (0, L))])
			cast = []
			for u, v in ace:
				x, y = sc.p(u, v, D)
				cast.append((x + CARD_LIFT * REACH, y - CARD_LIFT * RISE))
			sc.s._fill(ImageChops.multiply(own_mask(sc, cast), deck_top), (0, 0, 0, 104))
		top = lying_card(sc, ace_at[0], ace_at[1], D, ace_turn, face_up=True,
			w=W * scale_ace, l=L * scale_ace)
		return finish(sc, [top])
	return draw


ROUND2 = [
	("P2 round 1", None),
	("P2a bigger", deck_with_ace(27, 38, 7, (33, 62), (9, 14), 0.5)),
	("P2b ace less turned", deck_with_ace(27, 38, 7, (33, 62), (12, 16), 0.28)),
	("P2c ace on the deck", deck_with_ace(28, 39, 6, (32, 63), (15, 21), 0.18, 0.92)),
]

SKETCHES = [("P1 two on the floor", p1_fan_floor), ("P2 deck + ace", p2_deck),
	("P3 fan standing", p3_fan_up), ("P4 Klondike column", p4_column), ("P5 ace on the deck", p5_lean)]


def main():
	now = mi.parse(mi.load("distro/apps/patience/Patience.rdef", None))
	pairs = mi.parse(mi.load("haiku/src/apps/pairs/Pairs.rdef", None))
	row = [("Pairs (Haiku)", lambda z: mi.render(pairs, z)), ("Patience now", lambda z: mi.render(now, z))] + SKETCHES
	cw = 130
	for name, background, text in (("patience-round1.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("patience-round1-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
		sheet = Image.new("RGBA", (len(row) * cw + 20, 128 + 64 + 32 + 16 + 48 + 30), background)
		draw = ImageDraw.Draw(sheet)
		y = 10
		for size in (128, 64, 32, 16):
			for i, (label, f) in enumerate(row):
				sheet.alpha_composite(f(size), (10 + i * cw + (cw - size) // 2, y))
			y += size + 12
		for i, (label, f) in enumerate(row):
			draw.text((10 + i * cw + 6, y), label, fill=text)
		sheet.convert("RGB").save(OUT / name)



def sheet(row, name, sizes=(128, 64, 32, 16)):
	cw = 130
	for suffix, background, text in (("", (255, 255, 255, 255), (40, 40, 40, 255)),
			("-dark", (40, 44, 52, 255), (230, 230, 230, 255))):
		out = Image.new("RGBA", (len(row) * cw + 20, sum(sizes) + 12 * len(sizes) + 30), background)
		draw = ImageDraw.Draw(out)
		y = 10
		for size in sizes:
			for i, (label, f) in enumerate(row):
				out.alpha_composite(f(size), (10 + i * cw + (cw - size) // 2, y))
			y += size + 12
		for i, (label, f) in enumerate(row):
			draw.text((10 + i * cw + 6, y), label, fill=text)
		out.convert("RGB").save(OUT / f"{name}{suffix}.png")


def round2():
	"""Round 2 (owner, 20 Dec 2026): P2, the top card with its own line,
	and bigger. The owner also looked at the three card games of the HVIF
	Store (BeSpider, QSoloCards, LSkat); they are not drawn here."""
	sheet([(l, f or p2_deck) for l, f in ROUND2], "patience-round2")


P2B_SHADOW = deck_with_ace(27, 38, 7, (33, 62), (12, 16), 0.28, ace_shadow=True)


def chosen():
	"""The owner's choice (20 Dec 2026): P2b; round 3 gives the ace a
	shadow on the deck, next to Haiku's hard disk for the perspective."""
	now = mi.parse(mi.load("distro/apps/patience/Patience.rdef", None))
	disk = mi.parse(mi.load("haiku/src/kits/tracker/TrackerIcons.rdef",
		"3, \"BEOS:L:application/x-vnd.Be-volume\""))
	sheet([("Patience now", lambda z: mi.render(now, z)), ("Haiku hard disk", lambda z: mi.render(disk, z)),
		("P2b", ROUND2[2][1]), ("P2b + ace shadow", P2B_SHADOW)], "patience-p2b")


if __name__ == "__main__":
	main()
	round2()
	chosen()
