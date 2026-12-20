# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Doubles icon, round 1 (owner, 20 Dec 2026): directions in perspective.

Today's icon (scripts/generate-doubles-icon.py, owner 15 Dec 2026) is the
cube of Haiku's Sudoku icon four times, recoloured, without a shadow. The
owner asked for a new round in perspective, drawn like Writan's and
Patience's (ICON-PERSPECTIVE.md, sections 10 and 12): Haiku's floor axes,
light from the upper left, a round black line of 2.0 units, one flat shadow
on the floor straight to the right. The colours and the numbers are the
game's own (docs/design/DOUBLES.md, "Tiles"; Manrope Bold from
distro/fonts/manrope).

	D1  four tiles 2, 4, 8, 16 in a square of two by two, lying on the floor
	D2  a low board with those four tiles on it
	D3  two tiles with a 2 side by side, the front one sliding into the other
	D4  a tile with a 2 lying on a tile with a 2: the double
	D5  one big tile with a 2

	py docs/design/icon-perspective/doubles_sketches.py
"""

import pathlib

from PIL import Image, ImageChops, ImageDraw, ImageFont

import measure_icons as mi
from settings_sketches import SS
from writan_sketches import LINE_WIDTH, REACH, RISE, U, V, Scene, band, black, ramp
from patience_sketches import own_mask, sheet

OUT = pathlib.Path(__file__).resolve().parent
ROOT = OUT.parents[2]
FONT = ROOT / "distro" / "fonts" / "manrope" / "manrope-bold.ttf"

SLATE = (0x33, 0x41, 0x55, 255)
WHITE = (255, 255, 255, 255)
# tile colour, number colour (DOUBLES.md: light tints of R5 blue, then sky,
# R5 blue, seafoam and gold; slate text on light tiles and on gold)
TILES = {
	2: ((0xD6, 0xEA, 0xFF), SLATE),
	4: ((0x38, 0x98, 0xFF), WHITE),
	8: ((0x00, 0x84, 0xFF), WHITE),
	16: ((0x65, 0xB8, 0x91), WHITE),
	32: ((0xFF, 0xB8, 0x00), SLATE),
}


def shade(rgb, f):
	return tuple(max(0, min(255, int(c * f))) for c in rgb) + (255,)


def lighter(rgb, t):
	return tuple(int(c + (255 - c) * t) for c in rgb)


def text_on_top(sc, text, u0, v0, w, l, h, colour, scale=0.72):
	"""`text` printed on a tile's top (u0..u0+w, v0..v0+l at height h). It
	reads along v (to the upper right), its top toward +u, as Writan's
	lines do."""
	T = 256
	tex = Image.new("RGBA", (T, T), (0, 0, 0, 0))
	draw = ImageDraw.Draw(tex)
	size = int(T * scale) if len(text) == 1 else int(T * scale * 1.6 / len(text))
	font = ImageFont.truetype(str(FONT), size)
	box = draw.textbbox((0, 0), text, font=font)
	draw.text(((T - (box[2] - box[0])) / 2 - box[0], (T - (box[3] - box[1])) / 2 - box[1]),
		text, font=font, fill=colour)
	k = sc.s.w / 64.0
	fx, fy = sc.front
	det = U[0] * V[1] - U[1] * V[0]
	# pixel (X, Y) -> grid (x, y) -> (u, v) -> texture (v along x, u down)
	# u = ((x - fx) * V[1] - (y - fy + h) * V[0]) / det
	# v = ((y - fy + h) * U[0] - (x - fx) * U[1]) / det
	au, bu = V[1] / det / k, -V[0] / det / k
	cu = (-fx * V[1] - (-fy + h) * V[0]) / det
	av, bv = -U[1] / det / k, U[0] / det / k
	cv = ((-fy + h) * U[0] + fx * U[1]) / det
	sx, sy = T / l, T / w
	# tx = (v - v0) * sx ; ty = (u0 + w - u) * sy
	coeffs = (av * sx, bv * sx, (cv - v0) * sx,
		-au * sy, -bu * sy, (u0 + w - cu) * sy)
	layer = tex.transform((sc.s.w, sc.s.w), Image.AFFINE, coeffs, Image.BICUBIC)
	sc.s.img = Image.alpha_composite(sc.s.img, layer)


def tile(sc, u0, v0, w, l, h0, height, value, label=None):
	"""A tile of the game: a low box in its colour with its number on top;
	returns its mask."""
	rgb, ink = TILES[value]
	top = [(0.0, lighter(rgb, 0.35) + (255,)), (1.0, rgb + (255,))]
	sc.box(u0, u0 + w, v0, v0 + l, h0, h0 + height, top, shade(rgb, 0.82), shade(rgb, 0.62))
	text_on_top(sc, str(label if label is not None else value), u0, v0, w, l, h0 + height, ink)
	return own_mask(sc, hull_of(sc, u0, v0, w, l, h0, height))


def hull_of(sc, u0, v0, w, l, h0, height):
	from gear_sketches import hull
	return hull([sc.p(u, v, h) for u in (u0, u0 + w) for v in (v0, v0 + l)
		for h in (h0, h0 + height)])


def finish(sc, parts=()):
	for mask in parts:
		black(sc, band(mask, LINE_WIDTH))
	black(sc, band(sc.s.silhouette, LINE_WIDTH))
	return sc.s.done(wrench=False)


def square(sc, cells, size, gap, height, h0=0.0):
	"""Tiles in a grid, drawn back to front; cells: ((i, j), value)."""
	masks = []
	for (i, j), value in sorted(cells, key=lambda c: -(c[0][0] + c[0][1])):
		u0, v0 = i * (size + gap), j * (size + gap)
		masks.append(tile(sc, u0, v0, size, size, h0, height, value))
	return masks


def d1(size):
	sc = Scene(size, (32, 61))
	S, G, H = 16, 2, 5
	sc.box_shadow(0, 2 * S + G, 0, 2 * S + G, H)
	masks = square(sc, [((0, 0), 2), ((1, 0), 4), ((0, 1), 8), ((1, 1), 16)], S, G, H)
	return finish(sc, masks[:-1])


def d2(size):
	sc = Scene(size, (32, 62))
	B, S, G, H, P = 38, 16, 2, 4, 2
	sc.box_shadow(0, B, 0, B, P + H)
	board = [(0.0, (0x5B, 0x6B, 0x82, 255)), (1.0, (0x33, 0x41, 0x55, 255))]
	sc.box(0, B, 0, B, 0, P, board, (0x47, 0x55, 0x69, 255), (0x2A, 0x35, 0x45, 255))
	masks = []
	for (i, j), value in sorted([((0, 0), 2), ((1, 0), 4), ((0, 1), 8), ((1, 1), 16)],
			key=lambda c: -(c[0][0] + c[0][1])):
		masks.append(tile(sc, G + i * (S + G), G + j * (S + G), S, S, P, H, value))
	return finish(sc, masks)


def d3(size):
	sc = Scene(size, (30, 60))
	S, H = 20, 6
	sc.box_shadow(0, S, 0, 2 * S + 6, H)
	back = tile(sc, 0, S + 6, S, S, 0, H, 2)
	# speed lines behind the sliding tile, on the floor
	for k, du in enumerate((4, 10, 16)):
		a = sc.p(du, -3 - k * 1.5, 1)
		b = sc.p(du, -9 - k * 1.5, 1)
		sc.s.line(a, b, 1.2, (0x94, 0xA3, 0xB8, 255))
	front = tile(sc, 0, 0, S, S, 0, H, 2)
	return finish(sc, [front])


def d4(size):
	sc = Scene(size, (31, 61))
	S, H = 26, 6
	sc.box_shadow(0, S, 0, S, 2 * H + 1)
	low = tile(sc, 0, 0, S, S, 0, H, 2)
	high = tile(sc, 3, 2, S - 4, S - 4, H, H, 4)
	return finish(sc, [high])


def d5(size):
	sc = Scene(size, (32, 61))
	S, H = 33, 8
	sc.box_shadow(0, S, 0, S, H)
	tile(sc, 0, 0, S, S, 0, H, 8, "2")
	return finish(sc)


SKETCHES = [("D1 four tiles", d1), ("D2 board", d2), ("D3 sliding", d3),
	("D4 the double", d4), ("D5 one tile", d5)]


def main():
	now = mi.parse(mi.load("distro/apps/doubles/Doubles.rdef", None))
	disk = mi.parse(mi.load("haiku/src/kits/tracker/TrackerIcons.rdef",
		"3, \"BEOS:L:application/x-vnd.Be-volume\""))
	sheet([("Doubles now", lambda z: mi.render(now, z)), ("Haiku hard disk", lambda z: mi.render(disk, z))]
		+ SKETCHES, "doubles-round1")



# --- round 2: D4 --------------------------------------------------------------
# The owner chose D4. Learned from Patience: the top tile casts its shadow
# straight to the right onto the lower tile's top (kept to that top), and its
# own line runs round it.

def double(S, H, top_value, inset=(3, 2), shrink=4, front=(31, 61), lift_extra=0.0):
	def draw(size):
		sc = Scene(size, front)
		sc.box_shadow(0, S, 0, S, 2 * H + 1)
		tile(sc, 0, 0, S, S, 0, H, 2)
		u0, v0 = inset
		w = S - shrink
		# the shadow of the top tile on the lower tile's top
		lower_top = own_mask(sc, [sc.p(u, v, H) for u, v in ((0, 0), (S, 0), (S, S), (0, S))])
		cast = []
		for u in (u0, u0 + w):
			for v in (v0, v0 + w):
				x, y = sc.p(u, v, H)
				cast.append((x, y))
				cast.append((x + (H + lift_extra) * REACH, y - (H + lift_extra) * RISE))
		from gear_sketches import hull
		sc.s._fill(ImageChops.multiply(own_mask(sc, hull(cast)), lower_top), (0, 0, 0, 104))
		high = tile(sc, u0, v0, w, w, H, H, top_value)
		return finish(sc, [high])
	return draw


ROUND2 = [
	("D4 round 1", d4),
	("D4a 4 on 2, shadow", double(26, 6, 4)),
	("D4b 2 on 2, shadow", double(26, 6, 2)),
	("D4c thicker, bigger", double(29, 8, 4, inset=(3, 3), shrink=5, front=(31, 62))),
]


def round2():
	sheet(ROUND2, "doubles-round2")



# --- round 3: D4a bigger, and the perspective check ----------------------------

D4A_BIG = double(32, 6, 4, inset=(3, 3), shrink=5, front=(34, 61))


def perspective_check(icon, front, name):
	"""256 px next to Haiku's hard disk, with the floor axes through the
	front corner (red 26.6 degrees, blue 45), and the two over each other."""
	disk = mi.parse(mi.load("haiku/src/kits/tracker/TrackerIcons.rdef",
		"3, \"BEOS:L:application/x-vnd.Be-volume\""))
	for suffix, bg, fg in (("", (255, 255, 255, 255), (40, 40, 40)),
			("-dark", (40, 44, 52, 255), (230, 230, 230))):
		out = Image.new("RGBA", (3 * 290 + 30, 420), bg)
		draw = ImageDraw.Draw(out)
		a, b = mi.render(disk, 256), icon(256)
		out.alpha_composite(a, (15, 15))
		out.alpha_composite(b, (305, 15))
		both = a.copy()
		half = b.copy()
		half.putalpha(half.getchannel("A").point(lambda v: v // 2))
		both.alpha_composite(half)
		out.alpha_composite(both, (595, 15))
		for ox in (305, 595):
			fx, fy = front[0] * 4 + ox, front[1] * 4 + 15
			for axis, colour in ((U, (230, 60, 60)), (V, (40, 120, 230))):
				draw.line([(fx, fy), (fx + axis[0] * 240, fy + axis[1] * 240)], fill=colour, width=2)
		for i, z in enumerate((64, 32, 16)):
			out.alpha_composite(mi.render(disk, z), (40 + i * 90, 300))
			out.alpha_composite(icon(z), (330 + i * 90, 300))
		draw.text((15, 385), "Haiku: hard disk (volume)", fill=fg)
		draw.text((305, 385), "red = 26.6 deg axis, blue = 45 deg", fill=fg)
		draw.text((595, 385), "over each other", fill=fg)
		out.convert("RGB").save(OUT / f"{name}{suffix}.png")


def round3():
	now = mi.parse(mi.load("distro/apps/doubles/Doubles.rdef", None))
	sheet([("Doubles now", lambda z: mi.render(now, z)), ("D4a round 2", ROUND2[1][1]),
		("D4a bigger", D4A_BIG)], "doubles-round3")
	perspective_check(D4A_BIG, (34, 61), "doubles-perspective")


if __name__ == "__main__":
	main()
	round2()
	round3()
