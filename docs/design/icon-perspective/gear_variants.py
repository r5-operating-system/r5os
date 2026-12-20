# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Round 3 of the Settings icon sketches (owner, 19 Dec 2026): variants of
round 2's sketch 1, one gear standing upright on the Haiku floor axes.

Each variant changes one or two things against the base: the number and
shape of the teeth, spokes, thickness, the metal, or which way the gear
faces. All have the Haiku black outline and the shadow cast on the floor
straight to the right. Sketches in Pillow only.

	py docs/design/icon-perspective/gear_variants.py
"""

import math
import pathlib

from PIL import Image, ImageDraw

import measure_icons as mi
from gear_sketches import (GREY, GREY_WALL, LEFT_AXIS, RIGHT_AXIS, Plane, circle,
	fill_mask, floor_shadow_upright, lin, mask_of, shade)
from settings_sketches import Sketch

OUT = pathlib.Path(__file__).resolve().parent
# Outline width in 64-grid units. 1.5 matches the Haiku sample's dark edge
# (mean run 3.3 px at 64, 1.7 at 32; the gear: 2.9 and 1.7). Rounds 3 and 4
# used 2.0, which came out at 3.9 and 2.0: visibly heavier (owner, 19 Dec).
OUTLINE = 1.5
# The dark edge of the gear's front face (64-grid units). The owner tried
# 0.75 and 1.0 and chose none (19 Dec 2026): 0 is the most Haiku-like.
RIM = 0.0


def chosen_kw(face=None, wall=None):
	"""The chosen gear (owner, 19 Dec 2026): 8 teeth, R5 blue. Sized so the
	top tooth and its outline stay inside the 64 grid (rounds 3 and 4 ran
	the top tooth to y = 0 and cut the outline there): centre (26, 35),
	radii 23 and 17, thickness 8.5, same proportions as before. The shadow
	(reach 0.3, floor 63) ends at x = 61, 8 units past the gear and about 2
	below it; the Haiku sample: median 5 past (at most 18), about 2 below,
	never past 64. Rounds 3 and 4 had reach 0.55: 15 past, cut at 64."""
	# Size B (owner, 19 Dec 2026): the same perspective, scaled up from radius
	# 23 to 24.5, centre (27, 36); 50 x 61 and 2112 opaque pixels at 64
	# (was 48 x 58, 1873; Haiku median 59 x 60, 2220). Shadow ends at 63.4.
	return dict(face=face or BLUE, wall=wall or BLUE_WALL, teeth=8, r_out=24.5,
		r_root=24.5 * 17 / 23, top=0.45, thick=8.5 * 24.5 / 23,
		plane=Plane((27, 36), "upright"), rim=RIM, reach=0.3, shadow_floor=63)

STEEL = ((176, 184, 196, 255), (88, 96, 110, 255))
STEEL_WALL = ((40, 44, 52), (120, 128, 140))
BRASS = ((255, 236, 176, 255), (206, 146, 52, 255))
BRASS_WALL = ((110, 66, 16), (232, 184, 96))
BLUE = ((206, 228, 255, 255), (62, 128, 214, 255))
BLUE_WALL = ((26, 64, 120), (130, 176, 236))


class RightPlane(Plane):
	"""Upright, facing to the right: the gear's face lies along the right
	floor axis; its depth goes back along the left axis."""

	def __init__(self, centre):
		super().__init__(centre, "upright-right")

	def map(self, p):
		x, y = p
		cx, cy = self.centre
		return (cx + x * RIGHT_AXIS[0], cy + x * RIGHT_AXIS[1] - y)

	def depth(self, t):
		return (-t * LEFT_AXIS[0], -t * LEFT_AXIS[1])


def profile(r_out, r_root, teeth, shape="square", top=0.4, steps=10):
	"""The rim. shape: 'square' (straight flanks), 'round' (smooth teeth),
	'pointed' (narrow tips). `top` is the share of a tooth at full height."""
	points = []
	for tooth in range(teeth):
		for k in range(steps):
			f = k / steps
			a = 2 * math.pi * (tooth + f) / teeth
			if shape == "round":
				h = max(0.0, math.cos((f - 0.5) * 2 * math.pi)) ** 0.6
			else:
				rise = 0.1 if shape == "square" else 0.25
				start = 0.5 - top / 2 - rise
				if f < start or f >= 1 - start:
					h = 0.0
				elif f < start + rise:
					h = (f - start) / rise
				elif f < 1 - start - rise:
					h = 1.0
				else:
					h = (1 - start - f) / rise
			r = r_root + (r_out - r_root) * h
			points.append((r * math.cos(a), r * math.sin(a)))
	return points


def gear(s, plane, r_out=25, r_root=20, teeth=10, thick=9, face=GREY, wall=GREY_WALL,
		shape="square", top=0.4, spokes=0, hub=0.55, bore=0.28, floor_y=59, rim=0,
		reach=0.55, shadow_floor=None):
	floor_shadow_upright(s, plane, r_out, thick, shadow_floor or floor_y, reach=reach)
	front = [plane.map(p) for p in profile(r_out, r_root, teeth, shape, top)]
	dx, dy = plane.depth(thick)
	back = [(x + dx, y + dy) for x, y in front]
	for i in range(len(front)):
		a, b = front[i], front[(i + 1) % len(front)]
		a2, b2 = back[i], back[(i + 1) % len(front)]
		ex, ey = b[0] - a[0], b[1] - a[1]
		normal = (ey, -ex)
		mid = ((a[0] + b[0]) / 2 - plane.centre[0], (a[1] + b[1]) / 2 - plane.centre[1])
		if normal[0] * mid[0] + normal[1] * mid[1] < 0:
			normal = (-normal[0], -normal[1])
		fill_mask(s, mask_of(s, [a, b, b2, a2]), shade(wall, normal))
	lo = min(p[1] for p in front)
	hi = max(p[1] for p in front)
	fill_mask(s, mask_of(s, front), lambda size: lin(size, (0, lo), (0, hi), *face))
	if rim:
		# A dark line along the front face's edge, so each tooth stands apart
		# from the side walls behind it, as Haiku icons edge a face.
		colour = tuple(int(c * 0.6) for c in wall[0]) + (255,)
		ImageDraw.Draw(s.img).line(s.pts(front + front[:2]), fill=colour,
			width=max(1, round(rim * s.k)), joint="curve")
	dark = shade(wall, (1, 1))
	if spokes:
		# windows between the spokes, recessed (dark)
		r1, r2 = r_root * 0.82, r_root * hub * 1.15
		for k in range(spokes):
			a0 = 2 * math.pi * k / spokes + 0.25
			a1 = a0 + 2 * math.pi / spokes - 0.5
			window = [(r * math.cos(a0 + (a1 - a0) * j / 8), r * math.sin(a0 + (a1 - a0) * j / 8))
				for r, rng in ((r1, range(9)), ) for j in rng]
			window += [(r2 * math.cos(a1 - (a1 - a0) * j / 8), r2 * math.sin(a1 - (a1 - a0) * j / 8))
				for j in range(9)]
			fill_mask(s, mask_of(s, [plane.map(p) for p in window]), dark)
	if hub:
		ring = [plane.map(p) for p in circle(r_root * hub)]
		fill_mask(s, mask_of(s, ring), lambda size: lin(size, (0, hi), (0, lo), *face))
	if bore:
		fill_mask(s, mask_of(s, [plane.map(p) for p in circle(r_root * bore)]), dark)


def variant(**kw):
	def draw(size):
		s = Sketch(size)
		plane = kw.pop("plane", None) or Plane((27, 33), "upright")
		gear(s, plane, **kw)
		s.outline(OUTLINE)
		return s.done(wrench=False)
	return draw


def v(**kw):
	return lambda size: variant(**dict(kw))(size)


VARIANTS = [
	("a Base (10 teeth)", v()),
	("b 12 fine teeth", v(teeth=12, r_root=21, top=0.36)),
	("c 8 coarse teeth", v(teeth=8, r_root=18.5, top=0.45)),
	("d Round teeth", v(shape="round", teeth=10, r_root=20)),
	("e Pointed teeth", v(shape="pointed", top=0.2, r_root=19.5)),
	("f Five spokes", v(spokes=5, hub=0.42, bore=0.2)),
	("g Thick", v(thick=14, r_out=23, r_root=18.5)),
	("h Dark steel", v(face=STEEL, wall=STEEL_WALL)),
	("i Brass", v(face=BRASS, wall=BRASS_WALL)),
	("j R5 blue", v(face=BLUE, wall=BLUE_WALL)),
	("k Facing right", v(plane=RightPlane((33, 33)))),
	("l Spokes, blue", v(spokes=6, hub=0.42, bore=0.2, face=BLUE, wall=BLUE_WALL)),
]


def main():
	refs = [(label, mi.load(path, ident)) for label, path, ident in mi.HAIKU_SAMPLE
		if label in ("Terminal", "DiskProbe", "Tracker: prefs folder")]
	ref_items = [(l.replace("Tracker: ", ""), mi.parse(d)) for l, d in refs]
	cell = 150
	cols = 6
	entries = [(l, None, icon) for l, icon in ref_items] + [(l, f, None) for l, f in VARIANTS]
	rows = (len(entries) + cols - 1) // cols
	block = 186
	sheet = Image.new("RGBA", (cell * cols + 40, rows * block + 10), (255, 255, 255, 255))
	draw = ImageDraw.Draw(sheet)
	for i, (label, f, icon) in enumerate(entries):
		x0 = (i % cols) * cell + 20
		y0 = (i // cols) * block + 8
		big = f(96) if f else mi.render(icon, 96)
		sheet.alpha_composite(big, (x0 + (cell - 96) // 2, y0))
		x = x0 + 14
		for size in (16, 32, 48):
			img = f(size) if f else mi.render(icon, size)
			sheet.alpha_composite(img, (x, y0 + 104 + (48 - size)))
			x += size + 8
		draw.text((x0 + 6, y0 + 160), label, fill=(40, 40, 40, 255))
	sheet.convert("RGB").save(OUT / "settings-gears-round3.png")
	dark2 = Image.new("RGBA", (6 * 90 + 20, 2 * 80 + 10), (40, 44, 52, 255))
	for i, (label, f) in enumerate(VARIANTS):
		dark2.alpha_composite(f(64), (10 + (i % 6) * 90, 8 + (i // 6) * 80))
	dark2.convert("RGB").save(OUT / "settings-gears-round3-dark.png")


if __name__ == "__main__":
	main()


# Round 3b (owner, 19 Dec 2026): variant a in DiskProbe's colours, taken from
# haiku/src/apps/diskprobe/DiskProbe.rdef: body #ffffff to #d3d3d3, dark side
# #474747 to #a5a0a0, lighter side #7d7d7d to #d4d4d4, lens #dcf4ff to #6094aa.
DP_FACE = ((255, 255, 255, 255), (211, 211, 211, 255))
DP_WALL = ((71, 71, 71), (165, 160, 160))
DP_WALL_LIGHT = ((125, 125, 125), (212, 212, 212))
DP_LENS = ((220, 244, 255, 255), (96, 148, 170, 255))


def lens_hub(size, wall=DP_WALL):
	"""Variant a in DiskProbe's greys, with a hub in the colour of its lens."""
	s = Sketch(size)
	plane = Plane((27, 33), "upright")
	gear(s, plane, face=DP_FACE, wall=wall, hub=0, bore=0)
	ring = [plane.map(p) for p in circle(20 * 0.55)]
	lo = min(p[1] for p in ring)
	hi = max(p[1] for p in ring)
	fill_mask(s, mask_of(s, ring), lambda sz: lin(sz, (0, lo), (0, hi), *DP_LENS))
	fill_mask(s, mask_of(s, [plane.map(p) for p in circle(20 * 0.2)]), shade(wall, (1, 1)))
	s.outline()
	return s.done(wrench=False)


ROUND3B = [
	("a Base (now)", v()),
	("a1 DiskProbe greys", v(face=DP_FACE, wall=DP_WALL)),
	("a2 + lighter sides", v(face=DP_FACE, wall=DP_WALL_LIGHT)),
	("a3 + lens-blue hub", lens_hub),
]


def round3b():
	ref = mi.parse(mi.load("haiku/src/apps/diskprobe/DiskProbe.rdef", None))
	items = [("DiskProbe", lambda size: mi.render(ref, size))] + ROUND3B
	cell = 150
	for name, background, text in (("settings-gears-diskprobe.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("settings-gears-diskprobe-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
		sheet = Image.new("RGBA", (cell * len(items) + 20, 196), background)
		draw = ImageDraw.Draw(sheet)
		for i, (label, f) in enumerate(items):
			x0 = 10 + i * cell
			sheet.alpha_composite(f(96), (x0 + (cell - 96) // 2, 8))
			x = x0 + 14
			for size in (16, 32, 48):
				sheet.alpha_composite(f(size), (x, 112 + (48 - size)))
				x += size + 8
			draw.text((x0 + 6, 170), label, fill=text)
		sheet.convert("RGB").save(OUT / name)


if __name__ == "__main__" and "diskprobe" in __import__("sys").argv:
	round3b()


def pairs():
	"""Every variant directly next to DiskProbe, at 64, 32 and 16 px, the
	way two icons stand side by side in Tracker or the Deskbar."""
	ref = mi.parse(mi.load("haiku/src/apps/diskprobe/DiskProbe.rdef", None))
	items = VARIANTS + ROUND3B[1:]
	cols = 5
	cw, ch = 190, 150
	rows = (len(items) + cols - 1) // cols
	for name, background, text in (("settings-gears-pairs.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("settings-gears-pairs-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
		sheet = Image.new("RGBA", (cols * cw + 20, rows * ch + 10), background)
		draw = ImageDraw.Draw(sheet)
		for i, (label, f) in enumerate(items):
			x0 = 10 + (i % cols) * cw
			y0 = 8 + (i // cols) * ch
			sheet.alpha_composite(mi.render(ref, 64), (x0 + 20, y0))
			sheet.alpha_composite(f(64), (x0 + 92, y0))
			x = x0 + 20
			for size in (32, 16):
				y = y0 + 72 + (32 - size)
				sheet.alpha_composite(mi.render(ref, size), (x, y))
				sheet.alpha_composite(f(size), (x + size + 4, y))
				x += 2 * size + 24
			draw.text((x0 + 20, y0 + 112), label, fill=text)
		sheet.convert("RGB").save(OUT / name)


if __name__ == "__main__" and "pairs" in __import__("sys").argv:
	pairs()


def lineup():
	"""The grey variants and R5 blue in one row with DiskProbe, at 128, 64,
	32 and 16 px (owner, 19 Dec 2026)."""
	ref = mi.parse(mi.load("haiku/src/apps/diskprobe/DiskProbe.rdef", None))
	chosen = dict(VARIANTS + ROUND3B)
	items = [("DiskProbe", lambda size: mi.render(ref, size))] + [(k, chosen[k]) for k in (
		"a Base (10 teeth)", "a1 DiskProbe greys", "a2 + lighter sides", "a3 + lens-blue hub",
		"h Dark steel", "j R5 blue")]
	cw = 150
	for name, background, text in (("settings-gears-lineup.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("settings-gears-lineup-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
		sheet = Image.new("RGBA", (len(items) * cw + 20, 128 + 64 + 32 + 16 + 4 * 12 + 30), background)
		draw = ImageDraw.Draw(sheet)
		y = 10
		for size in (128, 64, 32, 16):
			for i, (label, f) in enumerate(items):
				sheet.alpha_composite(f(size), (10 + i * cw + (cw - size) // 2, y))
			y += size + 12
		for i, (label, f) in enumerate(items):
			draw.text((10 + i * cw + 10, y), label, fill=text)
		sheet.convert("RGB").save(OUT / name)


# Round 4 (owner, 19 Dec 2026): a1, h and j, each in four shapes, and all
# three among real Haiku program icons.
ROUND4_COLOURS = [("a1", DP_FACE, DP_WALL), ("h", STEEL, STEEL_WALL), ("j", BLUE, BLUE_WALL)]
ROUND4_SHAPES = [
	("base", {}),
	("8 coarse", {"teeth": 8, "r_root": 18.5, "top": 0.45}),
	("thick", {"thick": 14, "r_out": 23, "r_root": 18.5}),
	("spokes", {"spokes": 5, "hub": 0.42, "bore": 0.2}),
]


def round4():
	cw = 150
	for name, background, text in (("settings-gears-round4.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("settings-gears-round4-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
		sheet = Image.new("RGBA", (len(ROUND4_SHAPES) * cw + 20, len(ROUND4_COLOURS) * 170 + 10), background)
		draw = ImageDraw.Draw(sheet)
		for r, (cname, face, wall) in enumerate(ROUND4_COLOURS):
			for c, (sname, kw) in enumerate(ROUND4_SHAPES):
				f = v(face=face, wall=wall, **kw)
				x0, y0 = 10 + c * cw, 8 + r * 170
				sheet.alpha_composite(f(96), (x0 + (cw - 96) // 2, y0))
				x = x0 + 14
				for size in (16, 32, 48):
					sheet.alpha_composite(f(size), (x, y0 + 100 + (48 - size)))
					x += size + 8
				draw.text((x0 + 10, y0 + 152), f"{cname} {sname}", fill=text)
		sheet.convert("RGB").save(OUT / name)
	# among Haiku programs, at 32 and 16, as in a menu or a Tracker window
	names = ["Terminal", "Mail", "DiskProbe", "StyledEdit", "MediaPlayer", "People", "Expander"]
	refs = {l: mi.parse(mi.load(p, i)) for l, p, i in mi.HAIKU_SAMPLE if l in names}
	for name, background, text in (("settings-gears-context.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("settings-gears-context-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
		rows = []
		for cname, face, wall in ROUND4_COLOURS:
			gear_icon = v(face=face, wall=wall)
			row = [(n, (lambda icon: lambda size: mi.render(icon, size))(refs[n])) for n in names[:3]]
			row.append(("Settings " + cname, gear_icon))
			row += [(n, (lambda icon: lambda size: mi.render(icon, size))(refs[n])) for n in names[3:]]
			rows.append(row)
		width = 8 * 92 + 40
		sheet = Image.new("RGBA", (width, len(rows) * 110 + 10), background)
		draw = ImageDraw.Draw(sheet)
		for r, row in enumerate(rows):
			y0 = 8 + r * 110
			for c, (label, f) in enumerate(row):
				x0 = 10 + c * 92
				sheet.alpha_composite(f(32), (x0 + 30, y0))
				sheet.alpha_composite(f(16), (x0 + 38, y0 + 40))
				draw.text((x0 + 8, y0 + 64), label, fill=text)
		sheet.convert("RGB").save(OUT / name)


def teeth_compare():
	"""10 against 8 teeth for a1, h and j, at 64, 32, 24 and 16 px, next to
	DiskProbe (owner, 19 Dec 2026)."""
	ref = mi.parse(mi.load("haiku/src/apps/diskprobe/DiskProbe.rdef", None))
	items = [("DiskProbe", lambda size: mi.render(ref, size))]
	for cname, face, wall in ROUND4_COLOURS:
		items.append((f"{cname} 10 teeth", v(face=face, wall=wall)))
		items.append((f"{cname} 8 teeth", v(face=face, wall=wall, teeth=8, r_root=18.5, top=0.45)))
	cw = 100
	for name, background, text in (("settings-gears-teeth.png", (255, 255, 255, 255), (40, 40, 40, 255)),
			("settings-gears-teeth-dark.png", (40, 44, 52, 255), (230, 230, 230, 255))):
		sheet = Image.new("RGBA", (len(items) * cw + 20, 64 + 32 + 24 + 16 + 4 * 12 + 30), background)
		draw = ImageDraw.Draw(sheet)
		y = 10
		for size in (64, 32, 24, 16):
			for i, (label, f) in enumerate(items):
				sheet.alpha_composite(f(size), (10 + i * cw + (cw - size) // 2, y))
			y += size + 12
		for i, (label, f) in enumerate(items):
			draw.text((10 + i * cw + 6, y), label, fill=text)
		sheet.convert("RGB").save(OUT / name)


def deskbar_menu(screenshot):
	"""The three colours (8 teeth) pasted over the Settings icon in a QEMU
	screenshot of the Deskbar menu (owner, 19 Dec 2026). The icon spots are
	measured on that screenshot: the pinned row at 32 px, Recent at 20 px."""
	from PIL import ImageFont
	shot = Image.open(screenshot).convert("RGBA")
	background = shot.getpixel((740, 75))
	spots = [((748, 80), 32), ((748, 157), 20)]
	box = (729, 14, 1029, 420)
	panels = [("now: pebble", shot.crop(box))]
	for cname, face, wall in ROUND4_COLOURS:
		f = v(**chosen_kw(face, wall))
		img = shot.copy()
		for (x, y), size in spots:
			ImageDraw.Draw(img).rectangle((x - 2, y - 2, x + size + 1, y + size + 1), fill=background)
			img.alpha_composite(f(size), (x, y))
		panels.append((cname, img.crop(box)))
	w, h = box[2] - box[0], box[3] - box[1]
	sheet = Image.new("RGBA", (len(panels) * (w + 16) + 16, h + 40), (190, 205, 235, 255))
	draw = ImageDraw.Draw(sheet)
	for i, (label, panel) in enumerate(panels):
		sheet.alpha_composite(panel, (16 + i * (w + 16), 10))
		draw.text((20 + i * (w + 16), h + 16), label, fill=(30, 30, 30, 255))
	sheet.convert("RGB").save(OUT / "settings-gears-deskbar.png")
	zoom = sheet.crop((0, 0, sheet.width, 200)).resize((sheet.width * 2, 400), Image.LANCZOS)
	zoom.convert("RGB").save(OUT / "settings-gears-deskbar-zoom.png")


def settings_window(screenshot):
	"""The chosen gear (j, R5 blue, 8 teeth, no wrench; owner, 19 Dec 2026)
	pasted into a screenshot of the Settings window with the Deskbar menu
	open. Panel A swaps only the application icon (the Deskbar row); panel
	B also the Home page icon (title and list row). The spots are measured
	on that screenshot. The open menu is put back on top afterwards."""
	shot = Image.open(screenshot).convert("RGBA")
	gear_j = v(**chosen_kw())
	app_spots = [((1696, 127), 16)]
	home_spots = [((1318, 182), 48), ((385, 184), 20)]
	menu = (1356, 12, 1672, 408)

	def paste(img, spots):
		for (x, y), size in spots:
			for row in range(y - 2, y + size + 2):
				colour = img.getpixel((x - 3, row))
				ImageDraw.Draw(img).line((x - 2, row, x + size + 1, row), fill=colour)
			img.alpha_composite(gear_j(size), (x, y))

	a = shot.copy()
	paste(a, app_spots)
	b = shot.copy()
	paste(b, app_spots + home_spots)
	for img in (a, b):
		img.paste(shot.crop(menu), menu[:2])
	box = (350, 0, 1920, 790)
	for name, img in (("settings-gear-window-a.png", a), ("settings-gear-window-b.png", b)):
		img.crop(box).convert("RGB").save(OUT / name)


def outline_compare():
	"""The chosen gear with the old (2.0) and the new (1.5) outline between
	Haiku icons at 64, 32 and 16 px."""
	names = ["Terminal", "DiskProbe", "Mail"]
	refs = [(l, mi.parse(mi.load(p, i))) for l, p, i in mi.HAIKU_SAMPLE if l in names]
	global OUTLINE
	items = []
	for width in (2.0, 1.5):
		OUTLINE = width
		cache = {size: v(**chosen_kw())(size)
			for size in (64, 32, 16)}
		items.append((f"outline {width}", cache))
	OUTLINE = 1.5
	row = [(l, {size: mi.render(icon, size) for size in (64, 32, 16)}) for l, icon in refs]
	row = row[:2] + [items[0]] + [items[1]] + row[2:]
	cw = 110
	sheet = Image.new("RGBA", (len(row) * cw + 20, 64 + 32 + 16 + 3 * 12 + 34), (255, 255, 255, 255))
	draw = ImageDraw.Draw(sheet)
	y = 10
	for size in (64, 32, 16):
		for i, (label, imgs) in enumerate(row):
			sheet.alpha_composite(imgs[size], (10 + i * cw + (cw - size) // 2, y))
		y += size + 12
	for i, (label, imgs) in enumerate(row):
		draw.text((10 + i * cw + 10, y), label, fill=(40, 40, 40, 255))
	sheet.convert("RGB").save(OUT / "settings-gear-outline.png")
	zoom = sheet.crop((0, 86, sheet.width, 130)).resize((sheet.width * 3, 132), Image.NEAREST)
	zoom.convert("RGB").save(OUT / "settings-gear-outline-32.png")


def chosen_sheet():
	"""The chosen gear at 128, 64, 32 and 16 px next to DiskProbe, and its
	64 px version enlarged x4 so the outline can be checked all round."""
	ref = mi.parse(mi.load("haiku/src/apps/diskprobe/DiskProbe.rdef", None))
	f = v(**chosen_kw())
	sheet = Image.new("RGBA", (2 * 150 + 20 + 64 * 4 + 20, 64 * 4 + 20), (255, 255, 255, 255))
	for col, g in enumerate((lambda size: mi.render(ref, size), f)):
		y = 10
		x0 = 10 + col * 150
		for size in (128, 64, 32, 16):
			if size == 128:
				sheet.alpha_composite(g(128), (x0 + 11, y))
				y += 128 + 8
			else:
				sheet.alpha_composite(g(size), (x0 + 11 + (128 - size) // 2 if size == 64 else x0 + 11 + (0 if size == 32 else 44), y))
				if size != 32:
					y += size + 8
	big = Image.new("RGBA", (64, 64), (255, 255, 255, 255))
	big.alpha_composite(f(64))
	big = big.resize((256, 256), Image.NEAREST)
	ImageDraw.Draw(big).rectangle((0, 0, 255, 255), outline=(200, 60, 60, 255))
	sheet.alpha_composite(big, (2 * 150 + 20, 10))
	sheet.convert("RGB").save(OUT / "settings-gear-chosen.png")


class TurnedPlane(Plane):
	"""Upright like Plane, with the face turned a little more toward the
	viewer: the left floor axis keeps its 1:2 slope, the face is `fx` times
	wider along it."""

	def __init__(self, centre, fx):
		super().__init__(centre, "upright")
		self.fx = fx

	def map(self, p):
		x, y = p
		cx, cy = self.centre
		return (cx + x * LEFT_AXIS[0] * self.fx, cy + x * LEFT_AXIS[1] * self.fx - y)


def sized_kw(option):
	"""Size options for the chosen gear (owner, 19 Dec 2026: it looked small
	next to other icons). Measured at 64 px, opaque part: now 48 x 58, 1873
	pixels; the 29 Haiku icons: median 59 x 60, 2220 pixels."""
	kw = chosen_kw()
	if option == "B":		# same angle, larger: 50 x 61, 2112 px
		kw.update(plane=Plane((27, 36), "upright"), r_out=24.5, r_root=24.5 * 17 / 23,
			thick=8.5 * 24.5 / 23)
	elif option == "C":		# face turned toward the viewer: 56 x 61, 2290 px
		kw.update(plane=TurnedPlane((28, 35.5), 1.2), r_out=23.5, r_root=23.5 * 17 / 23,
			thick=8.5 * 23.5 / 23, reach=0.2)	# shadow ends at x = 63.8, 4.8 past
	return kw


def size_compare():
	names = ["Tracker: prefs folder", "DiskProbe", "Terminal", "Mail"]
	refs = [(l.replace("Tracker: ", ""), mi.parse(mi.load(p, i))) for l, p, i in mi.HAIKU_SAMPLE if l in names]
	row = [(l, (lambda icon: lambda size: mi.render(icon, size))(icon)) for l, icon in refs[:2]]
	row += [(f"gear {o}" + (" (now)" if o == "A" else ""), v(**sized_kw(o))) for o in "ABC"]
	row += [(l, (lambda icon: lambda size: mi.render(icon, size))(icon)) for l, icon in refs[2:]]
	cw = 110
	sheet = Image.new("RGBA", (len(row) * cw + 20, 128 + 64 + 32 + 16 + 4 * 12 + 30), (255, 255, 255, 255))
	draw = ImageDraw.Draw(sheet)
	y = 10
	for size in (128, 64, 32, 16):
		for i, (label, f) in enumerate(row):
			x = 10 + i * cw + (cw - size) // 2
			sheet.alpha_composite(f(size), (x, y))
		y += size + 12
	for i, (label, f) in enumerate(row):
		draw.text((10 + i * cw + 8, y), label, fill=(40, 40, 40, 255))
	sheet.convert("RGB").save(OUT / "settings-gear-size.png")
