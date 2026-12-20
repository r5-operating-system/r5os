# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The six CRT icons on the flat screen (F1), round 1 (owner, 20 Dec 2026).

	py docs/design/icon-perspective/crt_sketches.py

Terminal, ActivityMonitor, ProcessController, Pulse, ScreenSaver and
Screenshot draw Haiku's old CRT monitor. The owner: the screen becomes the
flat screen everywhere, in one round. Each sketch is F1 of
scripts/generate-screen-icons.py with that program's own picture on the
glass, written as real HVIF with floor_icon.py.
"""
import importlib.util
import math
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent


def _load(name, path):
	spec = importlib.util.spec_from_file_location(name, path)
	mod = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(mod)
	return mod


ROOT = HERE.parents[2]
g = _load("screen_icons", ROOT / "scripts" / "generate-screen-icons.py")
floor = g.floor

DARK_GLASS = ((44, 50, 60), (14, 16, 20))
GREEN = (120, 230, 40)
WHITE = (240, 244, 250)
GREY = (150, 158, 170)
INK = g.INK
YELLOW = g.YELLOW


def icon(parts, tops=()):
	styles, paths, shapes = [], [], []
	for polygon, fill in parts:
		if len(polygon) < 3:
			continue
		style = floor._gear.style_bytes(fill)
		if style not in styles:
			styles.append(style)
		paths.append(floor._gear.path_bytes(polygon))
		shapes.append(bytes([10, styles.index(style), 1, len(paths) - 1, 0]))
	for hv, matrix in tops:
		sa, pa = len(styles), len(paths)
		styles += hv.styles
		paths += hv.paths
		for shape in hv.shapes:
			shapes.append(shape.placed(sa, pa, matrix))
	blob = bytearray(b"ncif")
	for group in (styles, paths, shapes):
		blob.append(len(group))
		for item in group:
			blob += item
	return bytes(blob)


def screen(glass, wave=True, content=None, tops=()):
	"""F1, with `glass` (two colours), the wave or not, and content(at)
	returning parts on the glass in picture coordinates."""
	fl = floor.Floor(g.FRONT)
	W, D, H0, H1 = g.W, g.D, g.H0, g.H1
	FOOT, NECK = g.FOOT, g.NECK
	cast = [(u, v, h) for u in (0, W) for v in (0, D) for h in (H0, H1)]
	cast += [(u, v, FOOT[5]) for u in FOOT[:2] for v in FOOT[2:4]]
	cast += [(u, v, 0) for u in (FOOT[0] - 1.5, FOOT[1]) for v in (FOOT[2] - 1.5, FOOT[3] + 1.5)]
	parts = [(fl.cast(cast), floor.SHADOW)]

	def faces(box, top, left, right):
		f_left, f_right, f_top = fl.box(*box)
		return [(f_left, floor.solid(left)), (f_right, floor.solid(right)),
			(f_top, floor.linear(f_top, top[0], top[1]))]

	parts += [(fl.box_outline(*FOOT), floor.BLACK), (fl.box_outline(*NECK), floor.BLACK)]
	parts += faces(FOOT, g.STAND_TOP, g.STAND_LEFT, g.STAND_RIGHT)
	parts += faces(NECK, g.STAND_TOP, g.STAND_LEFT, g.STAND_RIGHT)
	panel = (0, W, 0, D, H0, H1)
	parts.append((fl.box_outline(*panel), floor.BLACK))
	parts += faces(panel, g.PANEL_TOP, g.RIM, g.PANEL_EDGE)
	R = g.RIM_WIDTH
	parts.append((fl.face([(W - R, 0, H0 + R), (R, 0, H0 + R), (R, 0, H1 - R), (W - R, 0, H1 - R)]),
		floor.solid(g.BEZEL)))
	at = g._glass(fl)
	gl = g._rect(at, 0, 0, 512, 512)
	parts.append((gl, floor.linear(gl, glass[0], glass[1])))
	if wave:
		w = [at(256 + 409 * math.cos(t), 563 + 251 * math.sin(t))
			for t in (2 * math.pi * i / 48 for i in range(48))]
		parts.append((floor.clip(w, gl), floor.solid(g.WAVE)))
	if content:
		parts += content(at, gl)
	return icon(parts, tops)


def poly_line(at, points, width):
	"""A polyline (picture coordinates) as quads, `width` in picture units."""
	out = []
	for (x0, y0), (x1, y1) in zip(points, points[1:]):
		L = math.hypot(x1 - x0, y1 - y0)
		nx, ny = -(y1 - y0) / L * width / 2, (x1 - x0) / L * width / 2
		out.append([at(x0 + nx, y0 + ny), at(x1 + nx, y1 + ny), at(x1 - nx, y1 - ny), at(x0 - nx, y0 - ny)])
	return out


def rect(at, x0, y0, x1, y1, colour, alpha=255):
	return (g._rect(at, x0, y0, x1, y1), floor.solid(colour, alpha))


def window(at, x0, y0, x1, y1, inside):
	"""A window with a yellow tab, its inside colour, as F4."""
	return [rect(at, x0 + 8, y0 + 10, x1 + 8, y1 + 10, (0, 0, 0), 70),
		rect(at, x0 - 3, y0 - 73, x0 + 233, y0 + 3, INK),
		rect(at, x0 - 3, y0 - 3, x1 + 3, y1 + 3, INK),
		rect(at, x0 + 3, y0 + 3, x1 - 3, y1 - 3, inside),
		rect(at, x0 + 3, y0 - 67, x0 + 227, y0 - 3, YELLOW)]


def prompt(at, x, y, size, colour):
	"""'>_' at (x, y), `size` high."""
	s = size
	parts = [(q, floor.solid(colour)) for q in poly_line(at, [(x, y), (x + s * 0.45, y + s * 0.5), (x, y + s)], s * 0.22)]
	parts.append(rect(at, x + s * 0.7, y + s * 0.85, x + s * 1.4, y + s * 1.05, colour))
	return parts


TRACE = [(40, 300), (150, 300), (190, 300), (215, 120), (245, 420), (275, 230), (300, 300), (472, 300)]


def t1(at, gl):
	parts = prompt(at, 60, 90, 120, WHITE)
	for k, x1 in enumerate((420, 330, 380)):
		parts.append(rect(at, 60, 270 + k * 70, x1, 300 + k * 70, GREY))
	return parts


def t2(at, gl):
	x0, y0, x1, y1 = 70, 150, 450, 430
	return window(at, x0, y0, x1, y1, (24, 26, 32)) + prompt(at, x0 + 40, y0 + 50, 110, WHITE) \
		+ [rect(at, x0 + 40, y0 + 200, x1 - 80, y0 + 226, GREY)]


def m1(at, gl):
	parts = [rect(at, 0, y, 512, y + 6, (60, 70, 60)) for y in (128, 256, 384)]
	parts += [rect(at, x, 0, x + 6, 512, (60, 70, 60)) for x in (128, 256, 384)]
	parts += [(q, floor.solid(GREEN)) for q in poly_line(at, TRACE, 36)]
	return parts


def m2(at, gl):
	x0, y0, x1, y1 = 70, 150, 450, 430
	tr = [(x0 + 20 + (x - 40) * (x1 - x0 - 40) / 432, y0 + 40 + (y - 120) * (y1 - y0 - 80) / 300) for x, y in TRACE]
	return window(at, x0, y0, x1, y1, (24, 26, 32)) + [(q, floor.solid(GREEN)) for q in poly_line(at, tr, 30)]


def zed(at, x, y, s, colour):
	return [(q, floor.solid(colour)) for q in poly_line(at, [(x, y), (x + s, y), (x, y + s), (x + s, y + s)], s * 0.2)]


def s1(at, gl):
	parts = []
	for x, y, r in ((90, 120, 10), (400, 90, 8), (330, 380, 9), (120, 400, 7), (460, 300, 7)):
		parts.append(rect(at, x - r, y - r, x + r, y + r, WHITE))
	parts += zed(at, 190, 250, 110, WHITE) + zed(at, 320, 150, 75, WHITE)
	return parts


def s2(at, gl):
	moon = [at(256 + 150 * math.cos(t), 256 + 150 * math.sin(t)) for t in (2 * math.pi * i / 40 for i in range(40))]
	bite = [at(320 + 140 * math.cos(t), 200 + 140 * math.sin(t)) for t in (2 * math.pi * i / 40 for i in range(40))]
	parts = [(moon, floor.solid((255, 214, 90))), (bite, floor.linear(gl, *DARK_GLASS))]
	for x, y, r in ((90, 100, 10), (440, 380, 9), (120, 430, 7), (450, 120, 8)):
		parts.append(rect(at, x - r, y - r, x + r, y + r, WHITE))
	return parts


def corners(at, gl):
	parts = []
	m, L, t = 70, 110, 22
	for cx, cy, dx, dy in ((m, m, 1, 1), (512 - m, m, -1, 1), (m, 512 - m, 1, -1), (512 - m, 512 - m, -1, -1)):
		parts.append(rect(at, min(cx, cx + dx * L), min(cy, cy + dy * t), max(cx, cx + dx * L), max(cy, cy + dy * t), WHITE))
		parts.append(rect(at, min(cx, cx + dx * t), min(cy, cy + dy * L), max(cx, cx + dx * t), max(cy, cy + dy * L), WHITE))
	return parts


def camera():
	"""Haiku's camera from ScreenshotApp's icon: its shapes from 10 on."""
	import measure_icons as mi
	hv = floor._Hvif(mi.load("haiku/src/apps/screenshot/ScreenshotApp.rdef", None))
	hv.shapes = hv.shapes[10:]
	return hv


SKETCHES = {
	"T1 Terminal": lambda: screen(DARK_GLASS, False, t1),
	"T2 Terminal, window": lambda: screen(g.GLASS, True, t2),
	"M1 monitors": lambda: screen(DARK_GLASS, False, m1),
	"M2 monitors, window": lambda: screen(g.GLASS, True, m2),
	"S1 ScreenSaver, Zz": lambda: screen(DARK_GLASS, False, s1),
	"S2 ScreenSaver, moon": lambda: screen(DARK_GLASS, False, s2),
	"C1 Screenshot, corners": lambda: screen(g.GLASS, True, corners),
	"C2 Screenshot, camera": lambda: screen(g.GLASS, True, corners,
		[(camera(), (0.42, 0, 0, 0.42, 34, 24))]),
}


CHOSEN = ["T1 Terminal", "M1 monitors", "S1 ScreenSaver, Zz", "C1 Screenshot, corners"]


def main():
	import measure_icons as mi
	from PIL import Image, ImageDraw
	old = [("Terminal", "haiku/src/apps/terminal/Terminal.rdef"),
		("ActivityMonitor", "haiku/src/apps/activitymonitor/ActivityMonitor.rdef"),
		("ScreenSaver", "haiku/src/preferences/screensaver/ScreenSaver.rdef"),
		("Screenshot", "haiku/src/apps/screenshot/ScreenshotApp.rdef")]
	row = [(n, mi.parse(mi.load(p, None))) for n, p in old] + [(k, mi.parse(f())) for k, f in SKETCHES.items()]
	cw = 140
	for name, bg, tx in (("crt-round1.png", (255, 255, 255), (40, 40, 40)),
			("crt-round1-dark.png", (40, 44, 52), (230, 230, 230))):
		out = Image.new("RGB", (cw * len(row) + 20, 128 + 64 + 32 + 16 + 48 + 30), bg)
		d = ImageDraw.Draw(out)
		y = 10
		for z in (128, 64, 32, 16):
			for i, (label, ic) in enumerate(row):
				im = mi.render(ic, z)
				out.paste(im, (10 + i * cw + (cw - z) // 2, y), im)
			y += z + 12
		for i, (label, ic) in enumerate(row):
			d.text((10 + i * cw + 4, y), label, fill=tx)
		out.save(HERE / name)


if __name__ == "__main__":
	main()
