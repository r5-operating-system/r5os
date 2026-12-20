# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Aomi icon, round 1 (owner, 20 Dec 2026): six directions for the web
browser, all drawn the Haiku way of ICON-PERSPECTIVE.md: floor axes, light
from the upper left, a round black line of 2.0 units round every part and a
shadow on the floor straight to the right (as Writan's, section 10). The
colours are Aomi's own (docs/design/AOMI-UI.md, "App icon", 26 Nov 2026):
the lagoon gradient and the blue ring.

	A  a globe of lagoon water with the blue ring round it as an orbit
	B  a compass lying on the floor, the needle in lagoon and blue
	C  a lighthouse, its lamp lit
	D  a sailboat on the lagoon
	E  a window standing upright, a lagoon wave on its page
	F  a drop of lagoon water with the blue ring round it

	py docs/design/icon-perspective/aomi_sketches.py
"""

import math
import pathlib

from PIL import Image, ImageChops, ImageDraw

import measure_icons as mi
from gear_sketches import hull
from settings_sketches import SS, Sketch
from writan_sketches import LINE_WIDTH, REACH, RISE, U, V, band, black, ramp

OUT = pathlib.Path(__file__).resolve().parent
ROOT = OUT.parents[2]

LAGOON = [(0.0, (0x5E, 0xEA, 0xD4)), (0.5, (0x14, 0xB8, 0xA6)), (1.0, (0x0E, 0x4F, 0x5C))]
RING = (0x4E, 0x7B, 0xFB, 255)
RING_DARK = (0x2C, 0x4C, 0xC0, 255)
WHITE = (255, 255, 255, 255)
LIGHT_GREY = (214, 220, 228, 255)
MID_GREY = (160, 168, 180, 255)
RED = (214, 64, 52, 255)
GOLD = (255, 214, 90, 255)
WOOD = [(0.0, (196, 140, 84)), (1.0, (120, 74, 36))]


def radial(cx, cy, r, stops):
	"""A ball's shading: light from the upper left, `stops` from the lit
	spot out to the rim."""
	def make(size):
		w = size * SS
		k = w / 64.0
		img = Image.new("RGBA", (w, w))
		lx, ly = (cx - r * 0.35) * k, (cy - r * 0.4) * k
		far = r * 1.45 * k
		px = []
		for y in range(w):
			for x in range(w):
				t = min(1.0, math.hypot(x - lx, y - ly) / far)
				for (a, ca), (b, cb) in zip(stops, stops[1:]):
					if t <= b:
						f = (t - a) / (b - a) if b > a else 0
						px.append(tuple(int(ca[i] + (cb[i] - ca[i]) * f) for i in range(3)) + (255,))
						break
		img.putdata(px)
		return img
	return make


class Pic:
	"""A sketch with a floor: p(u, v, h) from a front point, as Writan's."""

	def __init__(self, size, front=(32, 60)):
		self.s = Sketch(size)
		self.front = front

	def p(self, u, v, h=0.0):
		fx, fy = self.front
		return (fx + u * U[0] + v * V[0], fy + u * U[1] + v * V[1] - h)

	def floor_shadow(self, points):
		"""(floor point, height): a point `height` above that floor point,
		cast on the floor to the right; the hull is the shadow."""
		cast = []
		for (x, y), h in points:
			cast.append((x + h * REACH, y - h * RISE))
			cast.append((x, y))
		self.s.shadow(hull(cast))

	def ellipse(self, cx, cy, rx, ry, fill, start=0, end=360, n=64):
		pts = [(cx + rx * math.cos(math.radians(a)), cy + ry * math.sin(math.radians(a)))
			for a in [start + (end - start) * i / n for i in range(n + 1)]]
		self.s.poly(pts, fill)
		return pts

	def ring(self, cx, cy, rx, ry, width, front, back_alpha=None):
		"""An elliptic ring: the half behind (top) or in front (bottom)."""
		lo, hi = (0, 180) if front else (180, 360)
		outer = [(cx + (rx + width / 2) * math.cos(math.radians(a)),
			cy + (ry + width / 2) * math.sin(math.radians(a))) for a in range(lo, hi + 1, 3)]
		inner = [(cx + (rx - width / 2) * math.cos(math.radians(a)),
			cy + (ry - width / 2) * math.sin(math.radians(a))) for a in range(hi, lo - 1, -3)]
		colour = RING if front else RING_DARK
		self.s.poly(outer + inner, colour)

	def finish(self, lines=()):
		"""The black line: round each mask in `lines` (parts that lie over
		others), then round the whole silhouette."""
		for mask in lines:
			black(self, band(mask, LINE_WIDTH))
		black(self, band(self.s.silhouette, LINE_WIDTH))
		return self.s.done(wrench=False)


def part_mask(pic, before):
	return ImageChops.subtract(pic.s.silhouette, before)


# --- the six directions -------------------------------------------------

def globe(size):
	pic = Pic(size)
	cx, cy, r = 30, 33, 21
	floor = cy + r
	pic.floor_shadow([((cx + r * math.cos(a), floor), floor - cy - r * math.sin(a))
		for a in [2 * math.pi * i / 24 for i in range(24)]])
	pic.ring(cx, cy, 29, 8, 3.2, front=False)
	before = pic.s.silhouette.copy()
	pic.ellipse(cx, cy, r, r, radial(cx, cy, r, LAGOON))
	# meridians and a parallel, faint
	for rx in (8, 15):
		pic.s.line((cx, cy - r), (cx, cy + r), 0.1, (0, 0, 0, 0))
	for k, rx in enumerate((7.5, 15)):
		pts = [(cx + rx * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))) for a in range(-90, 91, 6)]
		for a, b in zip(pts, pts[1:]):
			pic.s.line(a, b, 0.9, (255, 255, 255, 90))
	for y in (cy - 10, cy, cy + 10):
		half = math.sqrt(max(0, r * r - (y - cy) ** 2))
		pic.s.line((cx - half, y), (cx + half, y), 0.9, (255, 255, 255, 90))
	ball = part_mask(pic, before)
	before = pic.s.silhouette.copy()
	pic.ring(cx, cy, 29, 8, 3.2, front=True)
	front = part_mask(pic, before)
	return pic.finish([front])


def compass(size):
	pic = Pic(size, (34, 60))
	R, H, cu, cv = 20, 4, 21, 21

	def circle(h, r=R):
		return [pic.p(cu + r * math.cos(t), cv + r * math.sin(t), h)
			for t in [2 * math.pi * i / 64 for i in range(64)]]

	pic.floor_shadow([(pt, H) for pt in circle(0)])
	lo, hi = circle(0), circle(H)
	pic.s.poly(hull(lo + hi), ramp(20, 60, WOOD))
	pic.s.poly(hi, ramp(20, 50, [(0, (250, 250, 252)), (1, (214, 220, 228))]))
	pic.s.poly(circle(H, R - 2.5), WHITE)
	for k in range(8):
		t = 2 * math.pi * k / 8
		a = pic.p(cu + (R - 3) * math.cos(t), cv + (R - 3) * math.sin(t), H)
		b = pic.p(cu + (R - 6 + (k % 2) * 1.5) * math.cos(t), cv + (R - 6 + (k % 2) * 1.5) * math.sin(t), H)
		pic.s.line(a, b, 1.1, (120, 128, 140, 255))
	# the needle, raised a little, from the lower left to the upper right
	before = pic.s.silhouette.copy()
	tip_n = pic.p(cu - 13, cv + 13, H + 1)
	tip_s = pic.p(cu + 13, cv - 13, H + 1)
	mid = pic.p(cu, cv, H + 1)
	side = pic.p(cu - 3, cv - 3, H + 1), pic.p(cu + 3, cv + 3, H + 1)
	pic.s.poly([tip_n, side[0], mid], ramp(10, 40, LAGOON[:2]))
	pic.s.poly([tip_n, side[1], mid], ramp(10, 40, LAGOON[1:]))
	pic.s.poly([tip_s, side[0], mid], (220, 226, 236, 255))
	pic.s.poly([tip_s, side[1], mid], RING)
	needle = part_mask(pic, before)
	pic.ellipse(mid[0], mid[1], 1.8, 1.2, (60, 64, 72, 255), )
	return pic.finish([needle])


def lighthouse(size):
	pic = Pic(size)
	cx, base, top = 28, 58, 16
	rb, rt = 12, 7.5

	def x_at(y, side):
		r = rb + (rt - rb) * (base - y) / (base - top)
		return cx + side * r

	pic.floor_shadow([((x_at(y, s), base), base - y) for y in (base, top - 16) for s in (-1, 1)])
	# the rock it stands on
	pic.ellipse(cx, base, rb + 6, 4.5, ramp(52, 62, [(0, (150, 156, 166)), (1, (96, 102, 112))]))
	# the tower: stripes, round shading from the left
	body = [(x_at(base, -1), base), (x_at(top, -1), top), (x_at(top, 1), top), (x_at(base, 1), base)]
	shade = lambda size, c0, c1: _hshade(cx - rb, cx + rb, c0, c1)(size)
	pic.s.poly(body, _hshade(cx - rb, cx + rb, (255, 255, 255), (178, 186, 198)))
	n = 4
	for i in range(n):
		if i % 2:
			continue
		y0 = top + (base - top) * i / n
		y1 = top + (base - top) * (i + 1) / n
		pic.s.poly([(x_at(y1, -1), y1), (x_at(y0, -1), y0), (x_at(y0, 1), y0), (x_at(y1, 1), y1)],
			_hshade(cx - rb, cx + rb, (94, 234, 212), (14, 110, 110)))
	# gallery, lamp room and roof
	pic.s.poly([(cx - rt - 3, top), (cx + rt + 3, top), (cx + rt + 3, top - 2.5), (cx - rt - 3, top - 2.5)],
		_hshade(cx - 12, cx + 12, (90, 100, 114), (44, 50, 60)))
	before = pic.s.silhouette.copy()
	pic.s.poly([(cx - 5.5, top - 2.5), (cx + 5.5, top - 2.5), (cx + 5.5, top - 10), (cx - 5.5, top - 10)],
		ramp(top - 10, top - 2.5, [(0, (255, 250, 210)), (1, (255, 200, 60))]))
	pic.s.poly([(cx - 7.5, top - 10), (cx + 7.5, top - 10), (cx, top - 16)], RING)
	pic.s.poly([(cx, top - 16), (cx + 7.5, top - 10), (cx + 2, top - 10)], RING_DARK)
	pic.s.line((cx, top - 16), (cx, top - 18.5), 1.2, (44, 50, 60, 255))
	# light beams
	beam = [(cx + 5.5, top - 7), (60, top - 14), (60, top + 1)]
	pic.s.poly(beam, (255, 230, 120, 140), body=False)
	return pic.finish()


def _hshade(x0, x1, c0, c1):
	def make(size):
		w = size * SS
		k = w / 64.0
		img = Image.new("RGBA", (w, w))
		row = []
		for x in range(w):
			t = min(1, max(0, (x / k - x0) / (x1 - x0)))
			row.append(tuple(int(c0[i] + (c1[i] - c0[i]) * t) for i in range(3)) + (255,))
		img.putdata(row * w)
		return img
	return make


def sailboat(size):
	pic = Pic(size, (36, 60))
	L, B, H = 40, 12, 6

	def hp(u, v, h):
		return pic.p(u, v, h)

	# water: a lagoon plate on the floor
	water = [pic.p(-6, -4, 0), pic.p(L + 4, -4, 0), pic.p(L + 4, B + 6, 0), pic.p(-6, B + 6, 0)]
	pic.floor_shadow([(pt, 1.5) for pt in water] + [(hp(u, B / 2, 0), h)
		for u, h in ((14, H + 38), (-2, H + 4), (L - 1, H + 2))])
	pic.s.poly(water, ramp(36, 62, LAGOON))
	# hull: pointed at the bow (u = L)
	keel = [hp(2, B / 2, 0), hp(L, B / 2, 2)]
	deck = [hp(0, 0, H), hp(L - 8, 0, H), hp(L + 2, B / 2, H + 1), hp(L - 8, B, H), hp(0, B, H)]
	side = [hp(0, 0, H), hp(L - 8, 0, H), hp(L + 2, B / 2, H + 1), hp(L, B / 2, 1), hp(L - 8, 1, 0), hp(2, 1, 0)]
	pic.s.poly(side, ramp(44, 58, [(0, (255, 255, 255)), (1, (190, 198, 210))]))
	pic.s.poly(deck, ramp(40, 54, WOOD))
	stern = [hp(0, 0, H), hp(0, B, H), hp(1, B - 1, 0), hp(1, 1, 0)]
	pic.s.poly(stern, (150, 158, 170, 255))
	# mast and sails, in the hull's plane
	mast_b, mast_t = hp(14, B / 2, H), hp(14, B / 2, H + 38)
	before = pic.s.silhouette.copy()
	main = [hp(14.5, B / 2, H + 37), hp(14.5, B / 2, H + 4), hp(-2, B / 2, H + 4)]
	jib = [hp(13.5, B / 2, H + 34), hp(L - 1, B / 2, H + 2), hp(14, B / 2, H + 2)]
	pic.s.poly(main, ramp(10, 50, [(0, (255, 255, 255)), (1, (206, 214, 226))]))
	pic.s.poly(jib, ramp(10, 50, [(0, (126, 158, 252)), (1, (46, 84, 200))]))
	sails = part_mask(pic, before)
	pic.s.line(mast_b, mast_t, 1.3, (60, 50, 40, 255))
	return pic.finish([sails])


def window(size):
	pic = Pic(size, (40, 61))
	W, Hh, D = 34, 40, 3
	# the window stands upright in the left floor plane (u along the left axis)
	corners = [pic.p(u, v, h) for u in (0, W) for v in (0, D) for h in (0, Hh)]
	pic.floor_shadow([(pic.p(u, v, 0), h) for u in (0, W) for v in (0, D) for h in (0, Hh)])
	front = [pic.p(0, 0, 0), pic.p(W, 0, 0), pic.p(W, 0, Hh), pic.p(0, 0, Hh)]
	side = [pic.p(0, 0, 0), pic.p(0, D, 0), pic.p(0, D, Hh), pic.p(0, 0, Hh)]
	top = [pic.p(0, 0, Hh), pic.p(W, 0, Hh), pic.p(W, D, Hh), pic.p(0, D, Hh)]
	pic.s.poly(side, (120, 128, 140, 255))
	pic.s.poly(top, (200, 206, 214, 255))
	pic.s.poly(front, (232, 236, 242, 255))
	# the yellow Haiku tab on top, the page with a lagoon wave
	before = pic.s.silhouette.copy()
	tab = [pic.p(W - 2, 0, Hh), pic.p(W - 20, 0, Hh), pic.p(W - 20, 0, Hh + 6), pic.p(W - 2, 0, Hh + 6)]
	pic.s.poly(tab, ramp(0, 30, [(0, (255, 232, 110)), (1, (240, 190, 30))]))
	tabm = part_mask(pic, before)
	page = [pic.p(2.5, 0, 3), pic.p(W - 2.5, 0, 3), pic.p(W - 2.5, 0, Hh - 3), pic.p(2.5, 0, Hh - 3)]
	pic.s.poly(page, WHITE)
	wave = []
	for i in range(41):
		u = 2.5 + (W - 5) * i / 40
		wave.append(pic.p(u, 0, 15 + 5 * math.sin(i / 40 * 2.4 * math.pi + 0.6)))
	wave += [pic.p(W - 2.5, 0, 3), pic.p(2.5, 0, 3)]
	pic.s.poly(wave, ramp(20, 60, LAGOON))
	sun = pic.p(W - 10, 0, Hh - 11)
	pic.ellipse(sun[0], sun[1], 4, 4, RING)
	return pic.finish([tabm])


def drop(size):
	pic = Pic(size)
	cx, cy, r = 30, 40, 17
	pts = [(cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))) for a in range(-60, 241, 4)]
	shape = [(cx, cy - r * 2.15)] + pts
	floor = cy + r
	pic.floor_shadow([((x, floor), floor - y) for x, y in shape])
	pic.ring(cx, cy + 3, 27, 7.5, 3.2, front=False)
	pic.s.poly(shape, radial(cx, cy - 4, r, LAGOON))
	hl = [(cx - 8 + 3.2 * math.cos(math.radians(a)), cy - 8 + 6 * math.sin(math.radians(a))) for a in range(0, 360, 10)]
	pic.s.poly(hl, (255, 255, 255, 110), body=False)
	before = pic.s.silhouette.copy()
	pic.ring(cx, cy + 3, 27, 7.5, 3.2, front=True)
	front = part_mask(pic, before)
	return pic.finish([front])


SKETCHES = [("A globe + ring", globe), ("B compass", compass), ("C lighthouse", lighthouse),
	("D sailboat", sailboat), ("E window + wave", window), ("F drop + ring", drop)]


def main():
	aomi = mi.parse((ROOT / "distro/artwork/aomi-icon.hvif").read_bytes())
	webpositive = mi.parse(mi.load("haiku/src/apps/webpositive/WebPositive.rdef", None))
	row = [("WebPositive", lambda z: mi.render(webpositive, z)),
		("Aomi now", lambda z: mi.render(aomi, z))] + SKETCHES
	cw = 130
	for name, background, text in (("aomi-round1.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("aomi-round1-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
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
