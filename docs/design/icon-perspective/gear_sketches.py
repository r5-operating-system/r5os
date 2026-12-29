# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Round 2 of the Settings icon sketches (owner, 19 Dec 2026): six gears.

1. one gear standing upright, on the Haiku floor axes
2. two gears in mesh
3. a gear lying on the floor, with Haiku's preferences wrench
4. an upright gear with the wrench beside it
5. an upright gear in the pebble's colours (blue to yellow)
6. for comparison: a flat gear on a rounded tile, seen from the front

1 to 5 have the Haiku black outline and a shadow straight to the right;
6 has neither (the flat style of other systems, drawn here from scratch).
Sketches in Pillow only; the real icon will be HVIF from a generator.

	py docs/design/icon-perspective/gear_sketches.py
"""

import math
import pathlib

from PIL import Image, ImageChops, ImageDraw, ImageFilter

import measure_icons as mi
from settings_sketches import Sketch, lin

OUT = pathlib.Path(__file__).resolve().parent

LEFT_AXIS = (2 / math.sqrt(5), 1 / math.sqrt(5))	# 1 down per 2 right
RIGHT_AXIS = (1 / math.sqrt(2), -1 / math.sqrt(2))	# 1 up per 1 right
LIGHT = (-0.7, -0.7)					# from the upper left

GREY = ((238, 242, 247, 255), (150, 162, 180, 255))
GREY_WALL = ((70, 82, 100), (190, 200, 214))
PEBBLE = ((56, 152, 255, 255), (255, 184, 0, 255))	# r5-symbol.svg stops
PEBBLE_WALL = ((24, 74, 140), (120, 180, 240))


def gear_profile(r_out, r_root, teeth, steps_per_tooth=8):
	"""Points of a gear's rim in its own plane, centre at 0."""
	points = []
	for tooth in range(teeth):
		for k in range(steps_per_tooth):
			f = k / steps_per_tooth
			a = 2 * math.pi * (tooth + f) / teeth
			# flank: root 0-0.2, rise 0.2-0.3, top 0.3-0.7, fall 0.7-0.8, root
			if f < 0.2 or f >= 0.8:
				r = r_root
			elif f < 0.3:
				r = r_root + (r_out - r_root) * (f - 0.2) / 0.1
			elif f < 0.7:
				r = r_out
			else:
				r = r_out - (r_out - r_root) * (f - 0.7) / 0.1
			points.append((r * math.cos(a), r * math.sin(a)))
	return points


def circle(r, n=40):
	return [(r * math.cos(2 * math.pi * i / n), r * math.sin(2 * math.pi * i / n))
		for i in range(n)]


class Plane:
	"""Maps a gear's own (x, y) to the icon: upright on the front face, or
	lying on the floor."""

	def __init__(self, centre, kind):
		self.centre = centre
		self.kind = kind

	def map(self, p):
		x, y = p
		cx, cy = self.centre
		if self.kind == "upright":
			return (cx + x * LEFT_AXIS[0], cy + x * LEFT_AXIS[1] - y)
		if self.kind == "floor":
			return (cx + x * LEFT_AXIS[0] + y * RIGHT_AXIS[0],
				cy + x * LEFT_AXIS[1] + y * RIGHT_AXIS[1])
		return (cx + x, cy - y)		# front

	def depth(self, t):
		"""The screen offset of the gear's back face, t units deep."""
		if self.kind == "upright":
			return (t * RIGHT_AXIS[0], t * RIGHT_AXIS[1])
		if self.kind == "floor":
			return (0.0, t)
		return (0.0, 0.0)


def shade(colours, normal):
	"""A wall colour for a side whose outward screen normal is `normal`:
	light where it faces the light, dark away from it."""
	dark, light = colours
	n = math.hypot(*normal) or 1
	d = -(normal[0] * LIGHT[0] + normal[1] * LIGHT[1]) / n	# 1 = faces light
	t = (1 - d) / 2
	t = t * t
	return tuple(int(light[i] + (dark[i] - light[i]) * (1 - t) * 0.9) for i in range(3)) + (255,)


def mask_of(s, points):
	m = Image.new("L", (s.w, s.w), 0)
	ImageDraw.Draw(m).polygon(s.pts(points), fill=255)
	return m


def fill_mask(s, mask, fill, body=True):
	s._fill(mask, fill)
	if body:
		s.silhouette = ImageChops.lighter(s.silhouette, mask)


def gear(s, plane, r_out, r_root, teeth, thick, face, wall, hub=True, rotate=0.0):
	rim = [(math.cos(rotate) * x - math.sin(rotate) * y, math.sin(rotate) * x + math.cos(rotate) * y)
		for x, y in gear_profile(r_out, r_root, teeth)]
	front = [plane.map(p) for p in rim]
	dx, dy = plane.depth(thick)
	back = [(x + dx, y + dy) for x, y in front]
	# side walls, back to front
	for i in range(len(front)):
		a, b = front[i], front[(i + 1) % len(front)]
		a2, b2 = back[i], back[(i + 1) % len(front)]
		ex, ey = b[0] - a[0], b[1] - a[1]
		normal = (ey, -ex)
		mid = ((a[0] + b[0]) / 2 - plane.centre[0], (a[1] + b[1]) / 2 - plane.centre[1])
		if normal[0] * mid[0] + normal[1] * mid[1] < 0:
			normal = (-normal[0], -normal[1])
		fill_mask(s, mask_of(s, [a, b, b2, a2]), shade(wall, normal))
	# the face, with a recessed hub
	lo = min(p[1] for p in front)
	hi = max(p[1] for p in front)
	fill_mask(s, mask_of(s, front), lambda size: lin(size, (0, lo), (0, hi), *face))
	if hub:
		ring = [plane.map(p) for p in circle(r_root * 0.55)]
		hole = [plane.map(p) for p in circle(r_root * 0.28)]
		fill_mask(s, mask_of(s, ring), lambda size: lin(size, (0, hi), (0, lo), *face))
		fill_mask(s, mask_of(s, hole), (60, 66, 78, 255))
	return front, back


def hull(points):
	points = sorted(set(points))
	if len(points) < 3:
		return points

	def cross(o, a, b):
		return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

	lower, upper = [], []
	for p in points:
		while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
			lower.pop()
		lower.append(p)
	for p in reversed(points):
		while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
			upper.pop()
		upper.append(p)
	return lower[:-1] + upper[:-1]


def floor_shadow_upright(s, plane, r_out, thick, floor_y, reach=0.55, rise=0.14):
	"""The gear's silhouette cast on the floor, straight to the right: each
	point is dropped to the floor and moved right by its height times
	`reach` (and back a little, `rise`, for the floor's perspective)."""
	pts = []
	for t in (0.0, thick):
		dx, dy = plane.depth(t)
		for x, y in circle(r_out, 48):
			px, py = plane.map((x, y))
			px, py = px + dx, py + dy
			h = max(0.0, floor_y - py)
			pts.append((px + h * reach, floor_y - h * rise))
			if h < 3:
				pts.append((px, py))
	s.shadow(hull(pts))


def finish(s, wrench=False):
	s.outline()
	return s.done(wrench=wrench)


def one_gear(size):
	s = Sketch(size)
	plane = Plane((27, 33), "upright")
	floor_shadow_upright(s, plane, 25, 9, 59)
	gear(s, plane, 25, 20, 10, 9, GREY, GREY_WALL)
	return finish(s)


def two_gears(size):
	s = Sketch(size)
	big = Plane((24, 30), "upright")
	small = Plane((45, 45), "upright")
	floor_shadow_upright(s, big, 22, 8, 57)
	gear(s, big, 22, 17.5, 10, 8, GREY, GREY_WALL)
	gear(s, small, 13, 10, 7, 6, ((255, 230, 180, 255), (226, 150, 60, 255)),
		((120, 70, 20), (240, 190, 120)), rotate=0.2)
	return finish(s)


def floor_gear(size):
	s = Sketch(size)
	plane = Plane((34, 34), "floor")
	rim = [plane.map(p) for p in gear_profile(26, 21, 10)]
	s.shadow([(x + 7, y + 8) for x, y in rim])
	gear(s, plane, 26, 21, 10, 8, ((255, 255, 255, 255), (176, 188, 206, 255)), GREY_WALL)
	return finish(s, wrench=True)


def gear_and_wrench(size):
	s = Sketch(size)
	plane = Plane((34, 28), "upright")
	floor_shadow_upright(s, plane, 22, 8, 52)
	gear(s, plane, 22, 17.5, 10, 8, GREY, GREY_WALL)
	return finish(s, wrench=True)


def pebble_gear(size):
	s = Sketch(size)
	plane = Plane((27, 33), "upright")
	floor_shadow_upright(s, plane, 25, 9, 59)
	gear(s, plane, 25, 20, 10, 9, PEBBLE, PEBBLE_WALL)
	return finish(s)


def flat_tile(size):
	"""Not the Haiku way: a flat gear on a rounded tile, front on."""
	w = size * 4
	k = w / 64.0
	img = Image.new("RGBA", (w, w), (0, 0, 0, 0))
	shadow = Image.new("L", (w, w), 0)
	ImageDraw.Draw(shadow).rounded_rectangle([5 * k, 7 * k, 59 * k, 61 * k], 13 * k, fill=90)
	shadow = shadow.filter(ImageFilter.GaussianBlur(1.5 * k))
	img.putalpha(shadow)
	tile = Image.new("L", (w, w), 0)
	ImageDraw.Draw(tile).rounded_rectangle([4 * k, 4 * k, 60 * k, 60 * k], 13 * k, fill=255)
	grad = Image.new("RGBA", (w, w))
	grad.putdata([(int(150 - 60 * y / w), int(156 - 60 * y / w), int(168 - 62 * y / w), 255)
		for y in range(w) for x in range(w)])
	grad.putalpha(tile)
	img = Image.alpha_composite(img, grad)
	gear_pts = [(32 * k + x * k, 32 * k - y * k) for x, y in gear_profile(20, 16, 10)]
	gm = Image.new("L", (w, w), 0)
	d = ImageDraw.Draw(gm)
	d.polygon(gear_pts, fill=255)
	d.ellipse([(32 - 6) * k, (32 - 6) * k, (32 + 6) * k, (32 + 6) * k], fill=0)
	metal = Image.new("RGBA", (w, w))
	metal.putdata([(int(246 - 50 * y / w), int(247 - 48 * y / w), int(250 - 44 * y / w), 255)
		for y in range(w) for x in range(w)])
	metal.putalpha(gm)
	img = Image.alpha_composite(img, metal)
	return img.resize((size, size), Image.BOX)


SKETCHES = [("1 One gear", one_gear), ("2 Two gears", two_gears),
	("3 On the floor", floor_gear), ("4 With wrench", gear_and_wrench),
	("5 Pebble colours", pebble_gear), ("6 Flat tile", flat_tile)]


def main():
	refs = [(label, mi.load(path, ident)) for label, path, ident in mi.HAIKU_SAMPLE
		if label in ("Terminal", "DiskProbe", "Tracker: prefs folder")]
	cell = 140
	cols = len(refs) + len(SKETCHES)
	sheet = Image.new("RGBA", (cell * cols, 4 * cell // 2 + 140 + 30), (255, 255, 255, 255))
	draw = ImageDraw.Draw(sheet)
	y = 8
	for size in (16, 32, 64, 128):
		items = [(l.replace("Tracker: ", ""), mi.render(mi.parse(d), size)) for l, d in refs]
		items += [(l, f(size)) for l, f in SKETCHES]
		for c, (label, img) in enumerate(items):
			sheet.alpha_composite(img, (c * cell + (cell - size) // 2, y))
		y += size + 10
	for c, label in enumerate([l.replace("Tracker: ", "") for l, d in refs] + [l for l, f in SKETCHES]):
		draw.text((c * cell + 12, y), label, fill=(40, 40, 40, 255))
	sheet = sheet.crop((0, 0, sheet.width, y + 18))
	sheet.convert("RGB").save(OUT / "settings-gears.png")
	# the same on a dark background, at 64
	dark = Image.new("RGBA", (cell * cols, 90), (40, 44, 52, 255))
	items = [mi.render(mi.parse(d), 64) for l, d in refs] + [f(64) for l, f in SKETCHES]
	for c, img in enumerate(items):
		dark.alpha_composite(img, (c * cell + (cell - 64) // 2, 12))
	dark.convert("RGB").save(OUT / "settings-gears-dark.png")


if __name__ == "__main__":
	main()
