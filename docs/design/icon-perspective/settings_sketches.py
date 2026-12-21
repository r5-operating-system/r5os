# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Sketches for a new Settings icon (owner, 19 Dec 2026): a new object drawn
the Haiku way, on the floor axes (1:2 down to the left of the front corner,
1:1 up to its right), with a black outline, a shadow straight to the right
and Haiku's preferences wrench (the last two shapes of Tracker's
R_PrefsDirIcon) on top.

Sketches only, in Pillow; the real icon will be HVIF from a generator.

	py docs/design/icon-perspective/settings_sketches.py
"""

import math
import pathlib

from PIL import Image, ImageChops, ImageDraw

import measure_icons as mi

OUT = pathlib.Path(__file__).resolve().parent
SS = 4


def lin(size, p0, p1, c0, c1):
	"""A linear gradient from c0 at p0 to c1 at p1 (64-unit coordinates)."""
	w = size * SS
	k = w / 64.0
	img = Image.new("RGBA", (w, w))
	px = []
	dx, dy = p1[0] - p0[0], p1[1] - p0[1]
	dd = dx * dx + dy * dy or 1
	for y in range(w):
		for x in range(w):
			t = ((x / k - p0[0]) * dx + (y / k - p0[1]) * dy) / dd
			t = 0 if t < 0 else 1 if t > 1 else t
			px.append(tuple(int(c0[i] + (c1[i] - c0[i]) * t) for i in range(4)))
	img.putdata(px)
	return img


class Sketch:
	def __init__(self, size):
		self.size = size
		self.w = size * SS
		self.k = self.w / 64.0
		self.img = Image.new("RGBA", (self.w, self.w), (0, 0, 0, 0))
		self.silhouette = Image.new("L", (self.w, self.w), 0)

	def pts(self, points):
		return [(x * self.k, y * self.k) for x, y in points]

	def poly(self, points, fill, body=True):
		mask = Image.new("L", (self.w, self.w), 0)
		ImageDraw.Draw(mask).polygon(self.pts(points), fill=255)
		self._fill(mask, fill)
		if body:
			self.silhouette = ImageChops.lighter(self.silhouette, mask)

	def ellipse(self, centre, rx, ry, fill, slope=0.0, body=True):
		"""An ellipse on a face: x along the face's floor edge (slope), y up."""
		cx, cy = centre
		points = []
		for i in range(48):
			t = 2 * math.pi * i / 48
			x = rx * math.cos(t)
			points.append((cx + x, cy + x * slope + ry * math.sin(t)))
		self.poly(points, fill, body)

	def line(self, a, b, width, colour):
		mask = Image.new("L", (self.w, self.w), 0)
		ImageDraw.Draw(mask).line(self.pts([a, b]), fill=255, width=int(width * self.k))
		self._fill(mask, colour)

	def _fill(self, mask, fill):
		if isinstance(fill, tuple):
			layer = Image.new("RGBA", (self.w, self.w), fill)
		else:
			layer = fill(self.size)
		alpha = ImageChops.multiply(layer.getchannel("A"), mask)
		layer.putalpha(alpha)
		self.img = Image.alpha_composite(self.img, layer)

	def shadow(self, points):
		mask = Image.new("L", (self.w, self.w), 0)
		ImageDraw.Draw(mask).polygon(self.pts(points), fill=255)
		layer = Image.new("RGBA", (self.w, self.w), (0, 0, 0, 104))
		layer.putalpha(ImageChops.multiply(layer.getchannel("A"), mask))
		self.img = Image.alpha_composite(layer, self.img)

	def outline(self, units=2.0):
		"""A black band of `units` (64 grid) around the silhouette, half of it
		outside, as a Haiku contour does. Worked out on a grid four times finer
		than the sketch, so the width is not rounded to whole sketch pixels."""
		from PIL import ImageFilter
		fine = 4
		big = self.silhouette.resize((self.w * fine, self.w * fine), Image.BILINEAR)
		big = big.point(lambda a: 255 if a >= 128 else 0)
		grow = max(1, round(units * self.k * fine / 2))
		band = ImageChops.subtract(big.filter(ImageFilter.MaxFilter(grow * 2 + 1)),
			big.filter(ImageFilter.MinFilter(grow * 2 + 1)))
		band = band.resize((self.w, self.w), Image.BOX)
		layer = Image.new("RGBA", (self.w, self.w), (0, 0, 0, 255))
		layer.putalpha(band)
		self.img = Image.alpha_composite(self.img, layer)

	def done(self, wrench=True):
		img = self.img.resize((self.size, self.size), Image.BOX)
		if wrench:
			# The wrench: the last two shapes of Tracker's R_PrefsDirIcon, the
			# same wrench the Settings icon uses (scripts/join-settings-icon.py).
			icon = mi.parse(mi.load("haiku/src/kits/tracker/TrackerIcons.rdef",
				"R_PrefsDirIcon"))
			icon["shapes"] = icon["shapes"][-2:]
			img = Image.alpha_composite(img, mi.render(icon, self.size))
		return img


# Colours: Haiku-like, never pure; light ends pastel.
METAL_FRONT = ((236, 241, 248, 255), (170, 184, 204, 255))
METAL_TOP = ((255, 255, 255, 255), (208, 218, 232, 255))
METAL_RIGHT = ((82, 98, 122, 255), (118, 134, 158, 255))
TRACK = (44, 48, 56, 255)
KNOBS = [(240, 158, 52, 255), (88, 178, 92, 255), (64, 128, 214, 255)]


def g(p0, p1, colours):
	return lambda size: lin(size, p0, p1, *colours)


def panel(s):
	"""A thin upright panel: a wide front face to the left of the front
	corner, a narrow side to its right."""
	fc, ft = (42, 60), (42, 30)		# front corner, floor and top
	lb, lt = (6, 42), (6, 12)		# left: 36 right, 18 up (1:2)
	rb, rt = (50, 52), (50, 22)		# right: 8 right, 8 up (1:1)
	bt = (14, 4)				# back top
	s.shadow([fc, rb, (63, 52), (55, 60)])
	s.poly([lb, fc, ft, lt], g((0, 12), (0, 60), METAL_FRONT))
	s.poly([fc, rb, rt, ft], g((42, 0), (50, 0), METAL_RIGHT))
	s.poly([lt, ft, rt, bt], g((6, 0), (50, 0), METAL_TOP))


def face_y(x, top):
	"""y on the front face at x, `top` units under its top edge."""
	return 12 + (x - 6) * 0.5 + top


def console(size):
	"""A: an upright panel with three sliders, right of the wrench."""
	s = Sketch(size)
	panel(s)
	for i, x in enumerate((22, 29, 36)):
		top, bottom = face_y(x, 5), face_y(x, 25)
		s.line((x, top), (x, bottom), 1.4, TRACK)
		y = top + (bottom - top) * (0.25, 0.7, 0.45)[i]
		s.poly([(x - 2.5, y - 1.25 - 1.5), (x + 2.5, y + 1.25 - 1.5), (x + 2.5, y + 1.25 + 1.5),
			(x - 2.5, y - 1.25 + 1.5)], KNOBS[i])
	s.outline()
	return s.done()


def desk(size):
	"""B: a low mixing desk lying on the floor, sliders on its top."""
	s = Sketch(size)
	fc, ft = (28, 60), (28, 50)
	lb, lt = (2, 47), (2, 37)
	rb, rt = (52, 36), (52, 26)
	bt = (26, 13)
	s.shadow([fc, rb, (63, 36), (40, 60)])
	s.poly([lb, fc, ft, lt], g((0, 37), (0, 60), METAL_FRONT))
	s.poly([fc, rb, rt, ft], g((28, 0), (52, 0), METAL_RIGHT))
	s.poly([lt, ft, rt, bt], g((2, 0), (52, 0), METAL_TOP))
	# three tracks on the top, parallel to the right edge (1 up per 1 right)
	for i, t in enumerate((0.5, 0.7, 0.9)):
		a = (lt[0] + (ft[0] - lt[0]) * t, lt[1] + (ft[1] - lt[1]) * t)
		start = (a[0] + 3, a[1] - 3)
		end = (a[0] + 21, a[1] - 21)
		s.line(start, end, 1.4, TRACK)
		u = (0.3, 0.75, 0.5)[i]
		c = (start[0] + (end[0] - start[0]) * u, start[1] + (end[1] - start[1]) * u)
		s.poly([(c[0] - 3, c[1] - 1.5), (c[0], c[1] - 3), (c[0] + 3, c[1] + 1.5), (c[0], c[1] + 3)],
			KNOBS[i])
	s.outline()
	return s.done()


def dials(size):
	"""C: an upright panel with two dials and a switch, right of the wrench."""
	s = Sketch(size)
	panel(s)
	for centre, colour in (((24, face_y(24, 10)), KNOBS[2]), ((35, face_y(35, 10)), KNOBS[0])):
		s.ellipse(centre, 4.4, 4.4, TRACK, slope=0.5)
		s.ellipse((centre[0] - 0.4, centre[1] - 0.6), 3.4, 3.4, colour, slope=0.5)
		s.line((centre[0] - 0.4, centre[1] - 0.6), (centre[0] - 0.4, centre[1] - 3.6), 0.9,
			(255, 255, 255, 230))
	x = 30
	y = face_y(x, 20)
	s.poly([(x, y), (x + 6, y + 3), (x + 6, y + 7), (x, y + 4)], TRACK)
	s.poly([(x + 1, y + 0.5), (x + 3.5, y + 1.75), (x + 3.5, y + 3.75), (x + 1, y + 2.5)], KNOBS[1])
	s.outline()
	return s.done()


def main():
	haiku = [(label, mi.load(path, ident)) for label, path, ident in mi.HAIKU_SAMPLE
		if label in ("Terminal", "DiskProbe", "Tracker: prefs folder")]
	current = mi.load("distro/settings/Settings.rdef", "0, \"BEOS:ICON\"")
	rows = []
	for size in (16, 32, 64):
		row = [("Terminal", mi.render(mi.parse(haiku[1][1]), size)),
			("DiskProbe", mi.render(mi.parse(haiku[2][1]), size)),
			("Prefs folder", mi.render(mi.parse(haiku[0][1]), size)),
			("Settings now", mi.render(mi.parse(current), size)),
			("A console", console(size)), ("B desk", desk(size)), ("C dials", dials(size))]
		rows.append(row)
	cell = 96
	sheet = Image.new("RGBA", (cell * 7, cell * 3 + 20), (255, 255, 255, 255))
	draw = ImageDraw.Draw(sheet)
	for r, row in enumerate(rows):
		for c, (label, img) in enumerate(row):
			x = c * cell + (cell - img.width) // 2
			y = r * cell + 8 + (64 - img.height) // 2
			sheet.alpha_composite(img, (x, y))
			if r == 2:
				draw.text((c * cell + 10, 3 * cell - 8), label, fill=(40, 40, 40, 255))
	sheet.convert("RGB").save(OUT / "settings-sketches.png")
	big = Image.new("RGBA", (128 * 3 + 40, 150), (255, 255, 255, 255))
	for i, f in enumerate((console, desk, dials)):
		big.alpha_composite(f(128), (10 + i * 138, 10))
	big.convert("RGB").save(OUT / "settings-sketches-128.png")


if __name__ == "__main__":
	main()
