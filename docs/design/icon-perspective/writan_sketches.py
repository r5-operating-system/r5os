# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Writan icon, round 1 (owner, 20 Dec 2026): six directions, all drawn the
Haiku way as decided in section 8 of ICON-PERSPECTIVE.md: on the floor
axes (left edge 1:2, right edge 1:1 from the front corner), light from the
upper left, the black outline (1.5 units) and a shadow on the floor
straight to the right.

	A  a sheet lying on the floor, text lines and the R5 bar
	B  a sheet standing upright, text lines and the R5 bar
	C  a sheet with a fountain pen lying on it
	D  a fountain-pen nib, standing, R5 blue
	E  a typewriter with a sheet in it
	F  a stack of sheets, the top one with the R5 bar

Sketches in Pillow only.

	py docs/design/icon-perspective/writan_sketches.py
"""

import math
import pathlib

from PIL import Image, ImageChops, ImageDraw

import measure_icons as mi
from gear_sketches import hull
from settings_sketches import SS, Sketch

OUT = pathlib.Path(__file__).resolve().parent
ROOT = OUT.parents[2]

# Screen directions of the three axes, per unit.
U = (-2 / math.sqrt(5), -1 / math.sqrt(5))	# along the left floor edge
V = (1 / math.sqrt(2), -1 / math.sqrt(2))	# along the right floor edge
REACH, RISE = 0.3, 0.14				# the shadow, as the gear's

PAPER = (255, 255, 255, 255)
PAPER_SIDE = (214, 218, 226, 255)
PAPER_DARK = (172, 178, 190, 255)
LINE = (168, 178, 194, 255)
PEBBLE = [(0.0, (0, 132, 255)), (0.45, (56, 152, 255)), (0.72, (101, 184, 145)),
	(1.0, (255, 184, 0))]			# r5-symbol.svg
BLUE = ((206, 228, 255, 255), (62, 128, 214, 255))
BLUE_SIDE = ((96, 150, 222, 255), (40, 90, 170, 255))
GOLD = ((255, 236, 170, 255), (206, 150, 40, 255))
STEEL = ((120, 128, 140, 255), (60, 66, 76, 255))


class Scene:
	def __init__(self, size, front):
		self.s = Sketch(size)
		self.front = front

	def p(self, u, v, h=0.0):
		fx, fy = self.front
		return (fx + u * U[0] + v * V[0], fy + u * U[1] + v * V[1] - h)

	def face(self, points, fill):
		self.s.poly([self.p(*q) for q in points], self.fill(fill, points))

	def fill(self, fill, points):
		if not isinstance(fill, list):
			return fill
		# a vertical gradient over the face: list of (offset, colour)
		ys = [self.p(*q)[1] for q in points]
		return ramp(min(ys), max(ys), fill)

	def box(self, u0, u1, v0, v1, h0, h1, top, left, right):
		"""A box: top, the face toward the left (v = v0) and the face
		toward the right (u = u0) are the ones the viewer sees."""
		self.face([(u0, v0, h0), (u1, v0, h0), (u1, v0, h1), (u0, v0, h1)], left)
		self.face([(u0, v0, h0), (u0, v1, h0), (u0, v1, h1), (u0, v0, h1)], right)
		self.face([(u0, v0, h1), (u1, v0, h1), (u1, v1, h1), (u0, v1, h1)], top)

	def shadow(self, points):
		"""Points (u, v, h) cast on the floor, straight to the right."""
		cast = []
		for u, v, h in points:
			x, y = self.p(u, v, 0)
			cast.append((x + h * REACH, y - h * RISE))
			cast.append((x, y))
		self.s.shadow(hull(cast))

	def box_shadow(self, u0, u1, v0, v1, h1, grow=0.0):
		self.shadow([(u, v, h1 + grow) for u in (u0, u1) for v in (v0, v1)]
			+ [(u, v, 0) for u in (u0 - 1.5, u1) for v in (v0 - 1.5, v1 + 1.5)])

	def done(self):
		self.s.outline(1.5)
		return self.s.done(wrench=False)


def ramp(y0, y1, stops):
	"""A vertical multi-stop gradient from y0 to y1 (64 units)."""
	def make(size):
		w = size * SS
		k = w / 64.0
		img = Image.new("RGBA", (w, w))
		px = []
		for y in range(w):
			t = 0 if y1 == y0 else min(1, max(0, (y / k - y0) / (y1 - y0)))
			for (a, ca), (b, cb) in zip(stops, stops[1:]):
				if t <= b:
					f = (t - a) / (b - a) if b > a else 0
					c = tuple(int(ca[i] + (cb[i] - ca[i]) * f) for i in range(3))
					break
			px.extend([c + (255,)] * w)
		img.putdata(px)
		return img
	return make


def two(c):
	return [(0.0, c[0][:3]), (1.0, c[1][:3])]


def pebble_bar(sc, points):
	"""The R5 bar: the pebble's colours along its length."""
	sc.face(points, PEBBLE)


# --- the six directions --------------------------------------------------

def sheet_on_floor(size):
	sc = Scene(size, (38, 60))
	U1, V1 = 36, 28
	sc.box_shadow(0, U1, 0, V1, 2)
	sc.box(0, U1, 0, V1, 0, 2, PAPER, PAPER_SIDE, PAPER_DARK)
	for i, v in enumerate((6, 10, 14, 18, 22)):
		u_end = 32 if i % 2 else 26
		sc.face([(5, v, 2), (u_end, v, 2), (u_end, v + 1.6, 2), (5, v + 1.6, 2)], LINE)
	pebble_bar(sc, [(30, 4, 2), (34, 4, 2), (34, 26, 2), (30, 26, 2)])
	return sc.done()


def sheet_upright(size):
	sc = Scene(size, (40, 61))
	U1, H1, D = 30, 42, 2
	sc.shadow([(u, v, H1) for u in (0, U1) for v in (0, D)])
	sc.box(0, U1, 0, D, 0, H1, PAPER, PAPER, PAPER_SIDE)
	# text on the face toward the left (v = 0)
	for i, h in enumerate((34, 29, 24, 19, 14)):
		u_end = 21 if i % 2 else 25
		sc.face([(5, 0, h), (u_end, 0, h), (u_end, 0, h + 2), (5, 0, h + 2)], LINE)
	pebble_bar(sc, [(25, 0, 8), (27.5, 0, 8), (27.5, 0, 38), (25, 0, 38)])
	return sc.done()


def sheet_and_pen(size):
	sc = Scene(size, (38, 59))
	U1, V1 = 36, 28
	sc.box_shadow(0, U1, 0, V1, 2)
	sc.box(0, U1, 0, V1, 0, 2, PAPER, PAPER_SIDE, PAPER_DARK)
	for i, v in enumerate((7, 11, 15, 19, 23)):
		u_end = 33 if i % 2 else 27
		sc.face([(6, v, 2), (u_end, v, 2), (u_end, v + 1.5, 2), (6, v + 1.5, 2)], LINE)
	# the pen lies across the sheet, along the right edge's direction
	u, h = 14, 2
	sc.shadow([(u, v, h + 6) for v in (-4, 36)])
	sc.box(u, u + 4.5, 2, 30, h, h + 4.5, two(BLUE), two(BLUE_SIDE), two(BLUE_SIDE))
	sc.box(u, u + 4.5, 30, 32, h, h + 4.5, two(GOLD), two(GOLD), two(GOLD))
	sc.face([(u, 2, h), (u + 4.5, 2, h), (u + 2.25, -6, h + 2.25)], two(GOLD))
	sc.face([(u, 2, h + 4.5), (u + 4.5, 2, h + 4.5), (u + 2.25, -6, h + 2.25)],
		[(0.0, (255, 246, 210)), (1.0, (230, 180, 70))])
	return sc.done()


def nib(size):
	sc = Scene(size, (40, 61))
	D = 4
	# the nib's outline in its own plane (u along the left edge, h up)
	shape = [(4, 0), (30, 0), (30, 6), (34, 16), (24, 38), (17, 49), (10, 38), (0, 16), (4, 6)]
	sc.shadow([(u, v, h) for u, h in shape for v in (0, D)])
	# the side wall toward the right (thickness along v)
	for (u0, h0), (u1, h1) in zip(shape, shape[1:] + shape[:1]):
		if u1 <= u0:
			continue
		sc.face([(u0, 0, h0), (u1, 0, h1), (u1, D, h1), (u0, D, h0)], two(BLUE_SIDE))
	sc.face([(u, 0, h) for u, h in shape], two(BLUE))
	# the collar, the slit and the breather hole
	sc.face([(4, 0, 0), (30, 0, 0), (30, 0, 6), (4, 0, 6)], two(GOLD))
	sc.s.line(sc.p(17, 0, 47), sc.p(17, 0, 25), 1.2, (30, 50, 90, 255))
	hole = [sc.p(17 + 2.4 * math.cos(t), 0, 24 + 2.4 * math.sin(t))
		for t in [2 * math.pi * i / 24 for i in range(24)]]
	sc.s.poly(hole, (30, 50, 90, 255))
	return sc.done()


def typewriter(size):
	sc = Scene(size, (36, 61))
	U1, V1, H1 = 38, 22, 12
	sc.shadow([(u, v, H1) for u in (0, U1) for v in (0, V1)]
		+ [(u, v, 30) for u in (8, 30) for v in (15, 17)])
	# the sheet, behind, standing up out of the platen
	sc.box(8, 30, 15, 16.5, H1, 30, PAPER, PAPER, PAPER_SIDE)
	for i, h in enumerate((26, 22, 18)):
		u_end = 24 if i % 2 else 27
		sc.face([(11, 15, h), (u_end, 15, h), (u_end, 15, h + 1.6), (11, 15, h + 1.6)], LINE)
	# body and platen
	sc.box(0, U1, 0, V1, 0, H1, two(STEEL), two(STEEL), [(0, (50, 56, 64)), (1, (30, 34, 40))])
	sc.box(2, U1 - 2, 12, 19, H1, H1 + 4, [(0, (70, 76, 86)), (1, (40, 44, 52))],
		[(0, (70, 76, 86)), (1, (40, 44, 52))], [(0, (40, 44, 52)), (1, (30, 32, 38))])
	# keys: three rows of light caps on the top
	for row, v in enumerate((2.5, 6, 9.5)):
		for k in range(6):
			u = 5 + row + k * 5
			sc.face([(u, v, H1), (u + 3, v, H1), (u + 3, v + 2.5, H1), (u, v + 2.5, H1)],
				(236, 240, 246, 255))
	# the R5 bar as the space bar
	pebble_bar(sc, [(8, 0.4, H1), (30, 0.4, H1), (30, 1.9, H1), (8, 1.9, H1)])
	return sc.done()


def stack(size):
	sc = Scene(size, (40, 60))
	sheets = [(0, 0, 0), (2.5, -1.5, 2), (5, -3, 4)]
	U1, V1 = 30, 26
	top = sheets[-1]
	sc.shadow([(u + top[0], v + top[1], 6) for u in (0, U1) for v in (0, V1)]
		+ [(u, v, 0) for u in (0, U1) for v in (0, V1)])
	for du, dv, h in sheets:
		sc.box(du, du + U1, dv, dv + V1, h, h + 2, PAPER, PAPER_SIDE, PAPER_DARK)
	du, dv, h = top
	for i, v in enumerate((5, 9, 13, 17, 21)):
		u_end = 22 if i % 2 else 17
		sc.face([(du + 5, dv + v, h + 2), (du + u_end, dv + v, h + 2),
			(du + u_end, dv + v + 1.5, h + 2), (du + 5, dv + v + 1.5, h + 2)], LINE)
	pebble_bar(sc, [(du + 23, dv + 3, h + 2), (du + 26, dv + 3, h + 2),
		(du + 26, dv + 22, h + 2), (du + 23, dv + 22, h + 2)])
	return sc.done()


SKETCHES = [
	("A sheet on the floor", sheet_on_floor),
	("B upright sheet", sheet_upright),
	("C sheet and pen", sheet_and_pen),
	("D pen nib", nib),
	("E typewriter", typewriter),
	("F stack of sheets", stack),
]


def main():
	refs = {l: mi.parse(mi.load(p, i)) for l, p, i in mi.HAIKU_SAMPLE if l in ("StyledEdit", "Mail")}
	writan = mi.parse((ROOT / "distro/artwork/writan-icon.hvif").read_bytes())
	row = [("StyledEdit", lambda z: mi.render(refs["StyledEdit"], z)),
		("Writan now", lambda z: mi.render(writan, z))] + SKETCHES
	cw = 130
	for name, background, text in (("writan-round1.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("writan-round1-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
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


if __name__ == "__main__":
	main()


# --- Round 2 (owner, 20 Dec 2026): C, but as large as StyledEdit --------
# Measured at 64 px: C was 54 x 39 with 1248 opaque pixels, StyledEdit 63 x
# 60 with 1989. A flat sheet stays low, so: C1 the sheet as wide as the
# icon allows; C2 a thick writing pad with the pen raised, as StyledEdit's
# pencil; C3 a thin sheet with the pen raised.

def raised_pen(sc, tip, angle, length, width=5.6, cast=True):
	"""A pen held up from its nib, drawn on the screen plane: the nib at
	`tip`, the cap end up to the right at `angle` degrees."""
	ax, ay = math.cos(math.radians(angle)), -math.sin(math.radians(angle))
	nx, ny = -ay, ax				# across the pen
	nib = 8.0
	x0, y0 = tip[0] + ax * nib, tip[1] + ay * nib
	x1, y1 = tip[0] + ax * length, tip[1] + ay * length
	w = width / 2
	# the shadow: the pen's height above the paper, cast to the right
	h = tip[1] - y1
	if cast:
		sc.s.shadow([tip, (x1 + h * REACH, tip[1] - h * RISE + 2),
			(x1 + h * REACH + 2, tip[1] - h * RISE + 4), (tip[0] + 2, tip[1] + 2)])
	body = [(x0 + nx * w, y0 + ny * w), (x1 + nx * w, y1 + ny * w),
		(x1 - nx * w, y1 - ny * w), (x0 - nx * w, y0 - ny * w)]
	top = min(p[1] for p in body)
	bottom = max(p[1] for p in body)
	sc.s.poly(body, ramp(top, bottom, two(BLUE)))
	cap = 6.0
	cx, cy = x1 - ax * cap, y1 - ay * cap
	sc.s.poly([(cx + nx * w, cy + ny * w), (x1 + nx * w, y1 + ny * w),
		(x1 - nx * w, y1 - ny * w), (cx - nx * w, cy - ny * w)], ramp(top, bottom, two(GOLD)))
	sc.s.poly([tip, (x0 + nx * w, y0 + ny * w), (x0 - nx * w, y0 - ny * w)],
		ramp(min(tip[1], y0) - 3, max(tip[1], y0) + 3, two(GOLD)))
	sc.s.line(tip, (tip[0] + ax * 5, tip[1] + ay * 5), 0.8, (90, 60, 10, 255))


def text_on_top(sc, U1, V1, h, start=6):
	for i, v in enumerate(range(start, int(V1) - 3, 4)):
		u_end = U1 - 6 if i % 2 else U1 - 12
		sc.face([(5, v, h), (u_end, v, h), (u_end, v + 1.5, h), (5, v + 1.5, h)], LINE)


def c1_wide(size):
	sc = Scene(size, (38, 61))
	U1, V1 = 40, 32
	sc.box_shadow(0, U1, 0, V1, 2)
	sc.box(0, U1, 0, V1, 0, 2, PAPER, PAPER_SIDE, PAPER_DARK)
	text_on_top(sc, U1, V1, 2)
	u, h = 15, 2
	sc.shadow([(u, v, h + 6) for v in (-4, 40)])
	sc.box(u, u + 5, 2, 34, h, h + 5, two(BLUE), two(BLUE_SIDE), two(BLUE_SIDE))
	sc.box(u, u + 5, 34, 36, h, h + 5, two(GOLD), two(GOLD), two(GOLD))
	sc.face([(u, 2, h), (u + 5, 2, h), (u + 2.5, -7, h + 2.5)], two(GOLD))
	sc.face([(u, 2, h + 5), (u + 5, 2, h + 5), (u + 2.5, -7, h + 2.5)],
		[(0.0, (255, 246, 210)), (1.0, (230, 180, 70))])
	return sc.done()


def c2_pad(size):
	sc = Scene(size, (36, 62))
	U1, V1, H = 36, 28, 6
	sc.box_shadow(0, U1, 0, V1, H)
	sc.box(0, U1, 0, V1, 0, H, PAPER, PAPER_SIDE, PAPER_DARK)
	# the pages of the pad, on its two sides
	for k in range(1, H, 1):
		sc.face([(0, 0, k), (U1, 0, k), (U1, 0, k + 0.35), (0, 0, k + 0.35)], PAPER_DARK)
		sc.face([(0, 0, k), (0, V1, k), (0, V1, k + 0.35), (0, 0, k + 0.35)], (140, 146, 158, 255))
	text_on_top(sc, U1, V1, H)
	raised_pen(sc, sc.p(16, 9, H), 52, 46)
	return sc.done()


def c3_raised(size):
	sc = Scene(size, (38, 62))
	U1, V1 = 38, 30
	sc.box_shadow(0, U1, 0, V1, 2)
	sc.box(0, U1, 0, V1, 0, 2, PAPER, PAPER_SIDE, PAPER_DARK)
	text_on_top(sc, U1, V1, 2)
	raised_pen(sc, sc.p(17, 9, 2), 52, 48)
	return sc.done()


ROUND2 = [("C (round 1)", sheet_and_pen), ("C1 wide", c1_wide), ("C2 pad, pen up", c2_pad),
	("C3 sheet, pen up", c3_raised)]


def round2():
	refs = {l: mi.parse(mi.load(p, i)) for l, p, i in mi.HAIKU_SAMPLE if l in ("StyledEdit", "Mail")}
	row = [("StyledEdit", lambda z: mi.render(refs["StyledEdit"], z))] + ROUND2 + [
		("Mail", lambda z: mi.render(refs["Mail"], z))]
	cw = 130
	for name, background, text in (("writan-round2.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("writan-round2-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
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


# --- Round 3 (owner, 20 Dec 2026): as StyledEdit does it -----------------
# Measured on StyledEdit's HVIF: its text lines run at +45 degrees (along
# the right floor axis), its pencil lies at 45 degrees and has a black
# outline of its own (a black shape under it), and its sheet is nearly
# square, 55 x 44 px. Round 2 ran the lines along the left axis, the pen
# had no outline (it lay inside the sheet's silhouette) and the sheet was
# 36 x 28 units.

def black_under(sc, points, by=1.5):
	"""A black copy of a convex part, `by` units larger, drawn under it."""
	# Round 4: grown the same width on every side (a dilated mask), not
	# outward from the middle, which left the long sides almost bare.
	from PIL import ImageFilter
	k = sc.s.k
	mask = Image.new("L", (sc.s.w, sc.s.w), 0)
	ImageDraw.Draw(mask).polygon(sc.s.pts(hull(points)), fill=255)
	r = max(1, round(by * k))
	mask = mask.filter(ImageFilter.MaxFilter(r * 2 + 1))
	sc.s._fill(mask, (0, 0, 0, 255))


def lines_along_v(sc, S, h, first=8, step=5, margin=5):
	"""Text lines along the right edge, as StyledEdit's."""
	for i, u in enumerate(range(first, int(S) - 4, step)):
		v_end = S - margin - (6 if i % 2 else 0)
		sc.face([(u, margin, h), (u, v_end, h), (u + 1.6, v_end, h), (u + 1.6, margin, h)], LINE)


def raised_pen_outlined(sc, tip, angle, length, width=6.0, cast=True):
	ax, ay = math.cos(math.radians(angle)), -math.sin(math.radians(angle))
	nx, ny = -ay, ax
	w = width / 2
	end = (tip[0] + ax * length, tip[1] + ay * length)
	black_under(sc, [tip, (end[0] + nx * w, end[1] + ny * w), (end[0] - nx * w, end[1] - ny * w),
		(tip[0] + ax * 8 + nx * w, tip[1] + ay * 8 + ny * w),
		(tip[0] + ax * 8 - nx * w, tip[1] + ay * 8 - ny * w)])
	raised_pen(sc, tip, angle, length, width, cast)


def flat_pen_outlined(sc, u, h, v0, v1, w=5):
	corners = [sc.p(uu, vv, hh) for uu in (u, u + w) for vv in (v0 - 9, v1 + 2) for hh in (h, h + w)]
	black_under(sc, corners)
	sc.box(u, u + w, v0, v1, h, h + w, two(BLUE), two(BLUE_SIDE), two(BLUE_SIDE))
	sc.box(u, u + w, v1, v1 + 2, h, h + w, two(GOLD), two(GOLD), two(GOLD))
	sc.face([(u, v0, h), (u + w, v0, h), (u + w / 2, v0 - 9, h + w / 2)], two(GOLD))
	sc.face([(u, v0, h + w), (u + w, v0, h + w), (u + w / 2, v0 - 9, h + w / 2)],
		[(0.0, (255, 246, 210)), (1.0, (230, 180, 70))])


def c1_square(size):
	sc = Scene(size, (33, 62))
	S = 33
	sc.box_shadow(0, S, 0, S, 2)
	sc.box(0, S, 0, S, 0, 2, PAPER, PAPER_SIDE, PAPER_DARK)
	lines_along_v(sc, S, 2)
	sc.shadow([(24, v, 8) for v in (-6, 36)])
	flat_pen_outlined(sc, 24, 2, 6, 36)
	return sc.done()


def c2_square(size):
	sc = Scene(size, (32, 62))
	S, H = 31, 6
	sc.box_shadow(0, S, 0, S, H)
	sc.box(0, S, 0, S, 0, H, PAPER, PAPER_SIDE, PAPER_DARK)
	for k in range(1, H):
		sc.face([(0, 0, k), (S, 0, k), (S, 0, k + 0.35), (0, 0, k + 0.35)], PAPER_DARK)
		sc.face([(0, 0, k), (0, S, k), (0, S, k + 0.35), (0, 0, k + 0.35)], (140, 146, 158, 255))
	lines_along_v(sc, S, H)
	raised_pen_outlined(sc, sc.p(13, 11, H), 45, 40)
	return sc.done()


def c3_square(size):
	sc = Scene(size, (32, 62))
	S = 32
	sc.box_shadow(0, S, 0, S, 2)
	sc.box(0, S, 0, S, 0, 2, PAPER, PAPER_SIDE, PAPER_DARK)
	lines_along_v(sc, S, 2)
	raised_pen_outlined(sc, sc.p(13, 11, 2), 45, 42)
	return sc.done()


ROUND3 = [("C1 square", c1_square), ("C2 square", c2_square), ("C3 square", c3_square)]


def round3():
	refs = {l: mi.parse(mi.load(p, i)) for l, p, i in mi.HAIKU_SAMPLE if l == "StyledEdit"}
	row = [("StyledEdit", lambda z: mi.render(refs["StyledEdit"], z))] + ROUND3
	cw = 140
	for name, background, text in (("writan-round3.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("writan-round3-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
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


# --- Round 4 (owner, 20 Dec 2026): C2, with the shadow right ------------
# Round 3 drew the pen's shadow as a streak from the nib to the right,
# floating beside the pad. StyledEdit (shape 0 of its HVIF) casts one flat
# shadow on the floor, drawn under everything: the sheets' shadow to the
# right, and only the part of the pencil's shadow that falls beyond the
# sheets, a small patch under its end. Here the pen is a line in space,
# from the nib on the pad to its end above the pad, and both ends are cast
# on the floor like every other point; the pad hides what falls under it.

PEN_DV, PEN_DH = 36, 8			# the pen, from its nib: along v, and up


def c2_final(size):
	sc = Scene(size, (32, 62))
	S, H = 31, 6
	nib = (13, 11, H)
	end = (13, 11 + PEN_DV, H + PEN_DH)
	sc.shadow([(u, v, h) for u0, v, h in (nib, end) for u in (u0 - 2.5, u0 + 2.5)])
	sc.box_shadow(0, S, 0, S, H)
	sc.box(0, S, 0, S, 0, H, PAPER, PAPER_SIDE, PAPER_DARK)
	for k in range(1, H):
		sc.face([(0, 0, k), (S, 0, k), (S, 0, k + 0.35), (0, 0, k + 0.35)], PAPER_DARK)
		sc.face([(0, 0, k), (0, S, k), (0, S, k + 0.35), (0, 0, k + 0.35)], (140, 146, 158, 255))
	lines_along_v(sc, S, H)
	a, b = sc.p(*nib), sc.p(*end)
	angle = math.degrees(math.atan2(a[1] - b[1], b[0] - a[0]))
	raised_pen_outlined(sc, a, angle, math.hypot(b[0] - a[0], b[1] - a[1]), cast=False)
	return sc.done()


def round4():
	refs = {l: mi.parse(mi.load(p, i)) for l, p, i in mi.HAIKU_SAMPLE if l == "StyledEdit"}
	row = [("StyledEdit", lambda z: mi.render(refs["StyledEdit"], z)),
		("C2 round 3", c2_square), ("C2 shadow fixed", c2_final)]
	cw = 140
	for name, background, text in (("writan-round4.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("writan-round4-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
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


# --- Round 5 (owner, 20 Dec 2026): one line width round the pen ---------
# Round 4's pen line was thicker where the pen sticks out past the pad:
# there the icon's outline (a band centred on the silhouette edge) lay on
# top of the black shape under the pen, 1.5 + 0.75 units. Both were also
# grown with a square filter, which is about 1.4 times wider on a slant.
# Now the pen and the whole icon get the same band: every point within
# LINE_WIDTH / 2 of the edge, measured round (a disc), drawn on top.

# Measured on the pad's lower edge at 128 px: round 4's line is 4.0 px
# high there; a round band of 2.0 units gives the same (1.5 gives 3.0).
LINE_WIDTH = 2.0


def band(mask, units):
	"""Points of the sketch within units / 2 of the mask's edge."""
	import numpy as np
	a = np.asarray(mask) >= 128
	r = units * mask.size[0] / 64.0 / 2
	ri = int(math.ceil(r))
	h, w = a.shape
	pad = np.pad(a, ri)
	grown = np.zeros_like(a)
	shrunk = np.ones_like(a)
	for dy in range(-ri, ri + 1):
		for dx in range(-ri, ri + 1):
			if dx * dx + dy * dy > r * r:
				continue
			win = pad[ri + dy:ri + dy + h, ri + dx:ri + dx + w]
			grown |= win
			shrunk &= win
	return Image.fromarray(((grown & ~shrunk) * 255).astype("uint8"), "L")


def black(sc, mask):
	layer = Image.new("RGBA", (sc.s.w, sc.s.w), (0, 0, 0, 255))
	layer.putalpha(mask)
	sc.s.img = Image.alpha_composite(sc.s.img, layer)


# StyledEdit's pencil lies at 45 degrees on the screen (the long edges of
# shapes 12 to 14 of its HVIF). A pen along v that rises 8 units would be
# at about 53 degrees. Tilting it toward the viewer by PEN_DU brings it
# to 45: on the screen -U adds (2, 1)/sqrt 5 per unit, so x = -y needs
# PEN_DH = 3 / sqrt 5 * PEN_DU.
PEN_DU = PEN_DH * math.sqrt(5) / 3


def c2_round5(size, pen_length=1.0):
	sc = Scene(size, (32, 62))
	S, H = 31, 6
	nib_at = (13, 11, H)
	f = pen_length
	end = (13 - PEN_DU * f, 11 + PEN_DV * f, H + PEN_DH * f)
	sc.shadow([(u, v, h) for u0, v, h in (nib_at, end) for u in (u0 - 2.5, u0 + 2.5)])
	sc.box_shadow(0, S, 0, S, H)
	sc.box(0, S, 0, S, 0, H, PAPER, PAPER_SIDE, PAPER_DARK)
	for k in range(1, H):
		sc.face([(0, 0, k), (S, 0, k), (S, 0, k + 0.35), (0, 0, k + 0.35)], PAPER_DARK)
		sc.face([(0, 0, k), (0, S, k), (0, S, k + 0.35), (0, 0, k + 0.35)], (140, 146, 158, 255))
	lines_along_v(sc, S, H)
	a, b = sc.p(*nib_at), sc.p(*end)
	angle = math.degrees(math.atan2(a[1] - b[1], b[0] - a[0]))
	before = sc.s.silhouette.copy()
	raised_pen(sc, a, angle, math.hypot(b[0] - a[0], b[1] - a[1]), 6.0, cast=False)
	pen = ImageChops.subtract(sc.s.silhouette, before)
	# the pen's own mask, also where it lies over the pad
	from PIL import ImageDraw as D
	pen = Image.new("L", (sc.s.w, sc.s.w), 0)
	ax, ay = math.cos(math.radians(angle)), -math.sin(math.radians(angle))
	nx, ny = -ay, ax
	L = math.hypot(b[0] - a[0], b[1] - a[1])
	pts = [a, (a[0] + ax * 8 + nx * 3, a[1] + ay * 8 + ny * 3),
		(a[0] + ax * L + nx * 3, a[1] + ay * L + ny * 3),
		(a[0] + ax * L - nx * 3, a[1] + ay * L - ny * 3),
		(a[0] + ax * 8 - nx * 3, a[1] + ay * 8 - ny * 3)]
	D.Draw(pen).polygon(sc.s.pts(pts), fill=255)
	black(sc, band(pen, LINE_WIDTH))
	black(sc, band(sc.s.silhouette, LINE_WIDTH))
	return sc.s.done(wrench=False)


def round5():
	refs = {l: mi.parse(mi.load(p, i)) for l, p, i in mi.HAIKU_SAMPLE if l == "StyledEdit"}
	row = [("StyledEdit", lambda z: mi.render(refs["StyledEdit"], z)),
		("C2 round 4", c2_final), ("C2 even line", c2_round5)]
	cw = 140
	for name, background, text in (("writan-round5.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("writan-round5-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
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


# --- Round 6 (owner, 20 Dec 2026): a shorter pen -------------------------
# The pen stuck out far past the pad. Same nib, same 45 degrees (all three
# components scale together), shorter.

ROUND6 = [("100 % (round 5)", 1.0), ("85 %", 0.85), ("75 %", 0.75), ("65 %", 0.65)]


def round6():
	refs = {l: mi.parse(mi.load(p, i)) for l, p, i in mi.HAIKU_SAMPLE if l == "StyledEdit"}
	row = [("StyledEdit", lambda z: mi.render(refs["StyledEdit"], z))] + [
		(label, lambda z, f=f: c2_round5(z, f)) for label, f in ROUND6]
	cw = 140
	for name, background, text in (("writan-round6.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("writan-round6-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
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
