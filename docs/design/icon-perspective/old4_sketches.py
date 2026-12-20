# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""tv, SoundRecorder, ShowImage and SerialConnect, round 1 (owner, 20 Dec
2026): their icons show objects of BeOS's time (a CRT television, a
cassette deck, a slide projector, a beige computer with a serial cable).
Each sketch is real HVIF, written with floor_icon.py on Haiku's floor axes.
The chosen ones are in scripts/generate-old-icons.py. V1, V2 and S2 use
scripts/generate-screen-icons.py (build_screen, from #5726) and
generate-crt-icons.py.
"""
import importlib.util
import math
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[3]


def _load(name, path):
	spec = importlib.util.spec_from_file_location(name, path)
	mod = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(mod)
	return mod


screen = _load("screen_icons", ROOT / "scripts" / "generate-screen-icons.py")
crt = _load("crt_icons", ROOT / "scripts" / "generate-crt-icons.py") if (ROOT / "scripts" / "generate-crt-icons.py").exists() else None
floor = screen.floor
solid, linear, BLACK, SHADOW = floor.solid, floor.linear, floor.BLACK, floor.SHADOW

DARK = ((44, 50, 60), (14, 16, 20))
WHITE = (240, 244, 250)
RED = ((255, 110, 100), (200, 20, 20))
METAL = ((236, 240, 246), (150, 160, 174))
METAL_L, METAL_R = (200, 206, 216), (118, 126, 140)
GRAPHITE = ((96, 102, 114), (40, 44, 52))
GRAPHITE_L, GRAPHITE_R = (70, 76, 88), (34, 38, 46)
PAPER = ((255, 255, 255), (0xE6, 0xEC, 0xF4))
PAPER_L, PAPER_R = (214, 218, 226), (172, 178, 190)
SKY = ((60, 150, 255), (170, 210, 255))
HILL = ((120, 200, 80), (50, 140, 50))
SUN = (255, 203, 0)


def circle(cx, cy, r, n=40, a0=0.0, a1=2 * math.pi):
	return [(cx + r * math.cos(a0 + (a1 - a0) * i / n), cy + r * math.sin(a0 + (a1 - a0) * i / n))
		for i in range(n + (0 if a1 - a0 >= 2 * math.pi else 1))]


def cylinder(fl, cu, cv, r, h0, h1, top, side, outline=True):
	"""An upright cylinder: its outline, its side, its top ellipse."""
	ring = circle(cu, cv, r)
	bottom = [fl.p(u, v, h0) for u, v in ring]
	upper = [fl.p(u, v, h1) for u, v in ring]
	parts = []
	if outline:
		parts.append((floor.grow(floor.hull(bottom + upper), floor.OUTLINE), BLACK))
	body = floor.hull(bottom + upper)
	parts.append((body, linear(body, *side) if isinstance(side[0], tuple) else solid(side)))
	parts.append((upper, linear(upper, *top) if isinstance(top[0], tuple) else solid(top)))
	return parts


def box(fl, u0, u1, v0, v1, h0, h1, top, left, right, outline=True):
	parts = [(fl.box_outline(u0, u1, v0, v1, h0, h1), BLACK)] if outline else []
	f_left, f_right, f_top = fl.box(u0, u1, v0, v1, h0, h1)
	return parts + [(f_left, solid(left)), (f_right, solid(right)), (f_top, linear(f_top, *top))]


def landscape(to, sun=(0.72, 0.28), hill=True):
	"""Sky, sun and a hill on a picture whose corners `to(x, y)` maps,
	x and y from 0 to 1 (y down)."""
	sky = [to(0, 0), to(1, 0), to(1, 1), to(0, 1)]
	parts = [(sky, linear(sky, *SKY))]
	parts.append(([to(*p) for p in circle(sun[0], sun[1], 0.11)], solid(SUN)))
	if hill:
		h = [to(x, y) for x, y in circle(0.35, 1.25, 0.75, 40, math.pi, 2 * math.pi)]
		parts.append((floor.clip(h, sky), linear(h, *HILL)))
		h = [to(x, y) for x, y in circle(0.95, 1.3, 0.6, 40, math.pi, 2 * math.pi)]
		parts.append((floor.clip(h, sky), linear(h, (90, 180, 70), (40, 120, 40))))
	return parts


# --- tv -----------------------------------------------------------------------

def tv_landscape(at, glass):
	return landscape(lambda x, y: at(x * 512, y * 512))


def tv_play(at, glass):
	tri = [at(200, 150), at(360, 256), at(200, 362)]
	return [(tri, solid(WHITE)), ([at(*p) for p in circle(440, 70, 26)], solid((230, 50, 50)))]


def V1():
	return screen.build_screen(screen.GLASS, False, tv_landscape)


def V2():
	return screen.build_screen(DARK, False, tv_play)


# --- SoundRecorder ----------------------------------------------------------------

def R1():
	"""A studio microphone on a round foot."""
	fl = floor.Floor((34, 63))
	cu, cv = 9, 9
	pts = [(cu + 11 * math.cos(t), cv + 11 * math.sin(t), h) for t in (i * math.pi / 8 for i in range(16)) for h in (0, 42)]
	parts = [(fl.cast(pts), SHADOW)]
	parts += cylinder(fl, cu, cv, 11, 0, 2.5, METAL, GRAPHITE)
	parts += cylinder(fl, cu, cv, 1.8, 2.5, 18, METAL, (120, 128, 142))
	parts += cylinder(fl, cu, cv, 8, 18, 33, GRAPHITE, GRAPHITE)
	parts += cylinder(fl, cu, cv, 8.1, 27, 29, RED, RED, outline=False)
	parts += cylinder(fl, cu, cv, 8, 33, 40, METAL, ((210, 216, 226), (140, 150, 164)))
	for k in range(4):
		h = 41.5 + k * 2.2
		ring = [fl.p(-11 + 8 * math.cos(t), -11 + 8 * math.sin(t), h) for t in (i * math.pi / 16 for i in range(-4, 13))]
		for a, b in zip(ring, ring[1:]):
			pass
	return floor.icon(parts)


def R2():
	"""A big round record button."""
	fl = floor.Floor((32, 62))
	parts = [(fl.cast([(16 + 18 * math.cos(t), 16 + 18 * math.sin(t), 7) for t in (i * math.pi / 8 for i in range(16))]), SHADOW)]
	parts += cylinder(fl, 16, 16, 18, 0, 5, METAL, GRAPHITE)
	parts += cylinder(fl, 16, 16, 11, 5, 8, RED, ((200, 30, 30), (140, 10, 10)))
	return floor.icon(parts)


# --- ShowImage --------------------------------------------------------------------

def P1():
	"""A photo with a white border, leaning back, with a landscape."""
	fl = floor.Floor((42, 61))
	W, L, T, lean = 35.0, 27.0, 1.6, math.radians(22)

	def at(u, v, h=0.0):
		return fl.p(u, 4 + v * math.sin(lean) + h * math.cos(lean), v * math.cos(lean) - h * math.sin(lean) + h)

	corners = [(0, 0), (W, 0), (W, L), (0, L)]
	parts = [(fl.cast([(u, 4 + v * math.sin(lean), v * math.cos(lean)) for u, v in corners]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, 6)]), SHADOW)]
	front = [at(u, v, T) for u, v in corners]
	back = [at(u, v, 0) for u, v in corners]
	parts.append((floor.grow(floor.hull(front + back), floor.OUTLINE), BLACK))
	parts.append((floor.hull(front + back), solid(PAPER_R)))
	parts.append((front, linear(front, *PAPER)))
	m = 3.0
	parts += landscape(lambda x, y: at(W - m - (W - 2 * m) * x, L - m - (L - 2 * m) * y, T))
	return floor.icon(parts)


def P2():
	"""Two photos lying on the floor, the top one with a landscape."""
	fl = floor.Floor((35, 60))
	parts = []
	W, L, T = 30.0, 23.0, 1.2
	parts.append((fl.cast([(u, v, T * 2 + 1) for u in (0, W) for v in (0, L + 8)]
		+ [(u, v, 0) for u in (-1.5, W + 4) for v in (-1.5, L + 9.5)]), SHADOW))
	# the lower photo, turned a little
	turn = math.radians(-10)
	def rot(u, v, cu=W / 2 + 2, cv=L / 2 + 6):
		du, dv = u - W / 2, v - L / 2
		return (cu + du * math.cos(turn) - dv * math.sin(turn), cv + du * math.sin(turn) + dv * math.cos(turn))
	lower = [rot(u, v) for u, v in ((0, 0), (W, 0), (W, L), (0, L))]
	top = [fl.p(u, v, T) for u, v in lower]
	bot = [fl.p(u, v, 0) for u, v in lower]
	parts.append((floor.grow(floor.hull(top + bot), floor.OUTLINE), BLACK))
	parts.append((floor.hull(top + bot), solid(PAPER_R)))
	parts.append((top, linear(top, *PAPER)))
	parts += box(fl, 0, W, 0, L, T, 2 * T, PAPER, PAPER_L, PAPER_R)
	m = 2.6
	parts += landscape(lambda x, y: fl.p(W - m - (W - 2 * m) * x, L - m - (L - 2 * m) * y, 2 * T))
	return floor.icon(parts)


# --- SerialConnect ------------------------------------------------------------------

def plug_parts(fl, u0=0.0, v0=0.0):
	"""A USB-C plug with its cable, lying along u."""
	parts = []
	# the cable, behind
	cable = [(u0 + 26, v0 + 2.2), (u0 + 34, v0 + 2.2), (u0 + 46, v0 + 10), (u0 + 46, v0 + 14.5),
		(u0 + 43.5, v0 + 14.5), (u0 + 43.5, v0 + 11), (u0 + 32.5, v0 + 4.6), (u0 + 26, v0 + 4.6)]
	pts = [fl.p(u, v, 1.6) for u, v in cable]
	parts.append((floor.grow(pts, floor.OUTLINE), BLACK))
	parts.append((pts, solid((50, 54, 62))))
	parts += box(fl, u0 + 9, u0 + 27, v0, v0 + 6.8, 0, 4.6, GRAPHITE, GRAPHITE_L, GRAPHITE_R)
	parts += box(fl, u0, u0 + 9.5, v0 + 0.9, v0 + 5.9, 0.9, 3.7, METAL, METAL_L, METAL_R)
	parts.append((fl.face([(u0 + 0.6, v0 + 0.9, 2.0), (u0 + 0.6, v0 + 5.9, 2.0),
		(u0 + 0.6, v0 + 5.9, 2.6), (u0 + 0.6, v0 + 0.9, 2.6)]), solid((30, 30, 34))))
	return parts


def S1():
	fl = floor.Floor((47, 46))
	parts = [(fl.cast([(u, v, 5) for u in (0, 46) for v in (0, 15)]), SHADOW)]
	return floor.icon(parts + plug_parts(fl))


def S2():
	"""The Terminal screen with a cable plugged in at its foot."""
	base = crt.ICONS["terminal"][0]() if crt else screen.build_screen(DARK, False, None)
	fl = floor.Floor((14, 62))
	parts = [(fl.cast([(u, v, 4) for u in (0, 24) for v in (0, 7)]), SHADOW)]
	plug = floor.icon(parts + plug_parts(fl))
	return floor.icon([], [(base, (1, 0, 0, 1, 0, 0)), (plug, (0.62, 0, 0, 0.62, 8, 20))])


SKETCHES = [("V1 tv, landscape", V1), ("V2 tv, play", V2), ("R1 microphone", R1),
	("R2 record button", R2), ("P1 photo standing", P1), ("P2 photos lying", P2),
	("S1 USB-C cable", S1), ("S2 screen + cable", S2)]


# --- tv, round 1b: a television, not a monitor (owner) -------------------------
# A wide 16:9 panel with a thin bezel; on two feet at its ends (V3) or on a
# low TV cabinet (V4). The picture is the landscape.

WOOD = ((214, 176, 130), (160, 118, 78))
WOOD_L, WOOD_R = (176, 136, 92), (128, 92, 58)


def tv_panel(fl, W, H0, H1, D=2.0, bezel=1.2):
	parts = [(fl.box_outline(0, W, 0, D, H0, H1), BLACK)]
	f_left, f_right, f_top = fl.box(0, W, 0, D, H0, H1)
	parts += [(f_left, solid((24, 26, 30))), (f_right, solid((90, 96, 108))),
		(f_top, linear(f_top, (70, 76, 88), (30, 33, 40)))]

	def to(x, y):
		return fl.p(W - bezel - (W - 2 * bezel) * x, 0, H1 - bezel - (H1 - H0 - 2 * bezel) * y)
	return parts + landscape(to)


def V3():
	fl = floor.Floor((44, 57))
	W, H0, H1 = 40.0, 5.0, 28.0
	feet = [(3, 7), (W - 7, W - 3)]
	cast = [(u, v, h) for u in (0, W) for v in (0, 2) for h in (H0, H1)]
	cast += [(u, v, 0) for a, b in feet for u in (a, b) for v in (-3, 7)]
	parts = [(fl.cast(cast), SHADOW)]
	for a, b in feet:
		foot = [(a, -3, 0), (b, -3, 0), (b, 7, 0), (a, 7, 0)]
		top = [(a + 1.5, 0.5, H0), (b - 1.5, 0.5, H0), (b - 1.5, 1.5, H0), (a + 1.5, 1.5, H0)]
		pts = [fl.p(*q) for q in foot + top]
		parts.append((floor.grow(floor.hull(pts), floor.OUTLINE), BLACK))
		parts.append((floor.hull(pts), linear(floor.hull(pts), (200, 206, 216), (110, 118, 132))))
	return floor.icon(parts + tv_panel(fl, W, H0, H1))


def V4():
	fl = floor.Floor((43, 61))
	W, H0, H1 = 38.0, 11.0, 32.0
	cab = (-1, W + 1, -5, 6, 0, 7.5)
	cast = [(u, v, h) for u in (cab[0], cab[1]) for v in (cab[2], cab[3]) for h in (cab[5],)]
	cast += [(u, v, h) for u in (0, W) for v in (0, 2) for h in (H1,)]
	parts = [(fl.cast(cast), SHADOW)]
	parts += box(fl, *cab, WOOD, WOOD_L, WOOD_R)
	# two doors on the cabinet's front
	for u0, u1 in ((cab[0] + 1.5, (cab[0] + cab[1]) / 2 - 0.6), ((cab[0] + cab[1]) / 2 + 0.6, cab[1] - 1.5)):
		parts.append((fl.face([(u0, cab[2], 1.5), (u1, cab[2], 1.5), (u1, cab[2], 6.0), (u0, cab[2], 6.0)]),
			solid((150, 110, 72))))
	# the stand on the cabinet
	parts += box(fl, W / 2 - 5, W / 2 + 5, -1, 4, 7.5, 8.5, METAL, METAL_L, METAL_R)
	parts += box(fl, W / 2 - 1.5, W / 2 + 1.5, 2, 3.5, 8.5, H0 + 1, METAL, METAL_L, METAL_R)
	return floor.icon(parts + tv_panel(fl, W, H0, H1))


SKETCHES = [("V3 tv on feet", V3), ("V4 tv on a cabinet", V4), ("R1 microphone", R1),
	("R2 record button", R2), ("P1 photo standing", P1), ("P2 photos lying", P2),
	("S1 USB-C cable", S1), ("S2 screen + cable", S2)]


# --- SoundRecorder, round 2 (owner: neither R1 nor R2) -----------------------
BLUE = ((0x9C, 0xC8, 0xFF), (0x00, 0x6A, 0xD6))
LCD = ((200, 226, 255), (150, 196, 240))


def red_dot(fl, cu, cv, h, r=4.5):
	return cylinder(fl, cu, cv, r, h, h + 1.6, RED, ((200, 30, 30), (140, 10, 10)))


def R3():
	"""A card lying on the floor with a sound wave, and a red record dot."""
	fl = floor.Floor((36, 60))
	W, L, T = 36.0, 26.0, 2.0
	parts = [(fl.cast([(u, v, T + 2) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + 1.5)]), SHADOW)]
	parts += box(fl, 0, W, 0, L, 0, T, PAPER, PAPER_L, PAPER_R)
	heights = [3, 7, 12, 6, 15, 9, 4, 11, 6, 3]
	for k, a in enumerate(heights):
		u = W - 5 - k * 2.9
		parts.append((fl.face([(u, L / 2 - a / 2 + 3, T), (u - 1.8, L / 2 - a / 2 + 3, T),
			(u - 1.8, L / 2 + a / 2 + 3, T), (u, L / 2 + a / 2 + 3, T)]), linear(fl.face([(u, 0, T), (u, L, T)]) + [fl.p(u - 2, L / 2, T)], *BLUE)))
	parts += red_dot(fl, W - 7, 6, T)
	return floor.icon(parts)


def R5():
	"""A handheld digital recorder standing up: a grille on top, a small
	screen with a wave, a red button."""
	fl = floor.Floor((38, 61))
	W, D, H = 20.0, 6.0, 44.0
	parts = [(fl.cast([(u, v, H) for u in (0, W) for v in (0, D)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, D + 1.5)]), SHADOW)]
	parts.append((fl.box_outline(0, W, 0, D, 0, H), BLACK))
	for h0, h1, top, left, right in ((0, 32, GRAPHITE, GRAPHITE_L, GRAPHITE_R), (32, H, METAL, METAL_L, METAL_R)):
		f_left, f_right, f_top = fl.box(0, W, 0, D, h0, h1)
		parts += [(f_left, solid(left)), (f_right, solid(right)), (f_top, linear(f_top, *top))]
	for k in range(5):
		h = 34 + k * 2
		parts.append((fl.face([(W - 2, 0, h), (2, 0, h), (2, 0, h + 0.7), (W - 2, 0, h + 0.7)]), solid((120, 128, 142))))
	scr = fl.face([(W - 3, 0, 18), (3, 0, 18), (3, 0, 29), (W - 3, 0, 29)])
	parts.append((scr, linear(scr, *LCD)))
	for k, a in enumerate([2, 5, 8, 4, 9, 6, 3, 7, 4, 2]):
		u = W - 4.5 - k * 1.3
		parts.append((fl.face([(u, 0, 23.5 - a / 2), (u - 0.7, 0, 23.5 - a / 2), (u - 0.7, 0, 23.5 + a / 2), (u, 0, 23.5 + a / 2)]), solid((0, 106, 214))))
	ring = [fl.p(W / 2 + 4 * math.cos(t), 0, 9 + 4 * math.sin(t)) for t in (i * math.pi / 16 for i in range(32))]
	parts.append((ring, linear(ring, *RED)))
	return floor.icon(parts)


def R6():
	"""Sound bars standing on the floor, a red record button in front."""
	fl = floor.Floor((40, 61))
	heights = [10, 20, 30, 16, 24, 12]
	parts = [(fl.cast([(u, v, h) for k, h in enumerate(heights) for u in (k * 7, k * 7 + 4.5) for v in (8, 12.5)]
		+ [(u, v, 0) for u in (-1.5, 36) for v in (6, 13)]), SHADOW)]
	for k, h in reversed(list(enumerate(heights))):
		parts += box(fl, k * 7, k * 7 + 4.5, 8, 12.5, 0, h, BLUE, (90, 150, 230), (30, 90, 180))
	parts += cylinder(fl, 14, -6, 9, 0, 3, METAL, GRAPHITE)
	parts += cylinder(fl, 14, -6, 5.5, 3, 5, RED, ((200, 30, 30), (140, 10, 10)))
	return floor.icon(parts)


SKETCHES = [("R1 microphone (round 1)", R1), ("R3 wave card", R3), ("R5 handheld recorder", R5), ("R6 sound bars", R6)]
