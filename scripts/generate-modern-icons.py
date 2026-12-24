#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of Installer, CodyCam, Network, RemoteDesktop, DriveSetup,
Tracker's Disks, NetworkStatus, BootManager and CharacterMap.

Haiku's icons of these show things of another time: a CD, a ball webcam, a
tower computer, a torn picture, an open hard disk and a floppy disk; or do not
fit the other icons: a boot and a treasure map. Chosen by the owner on 22 Dec
2026 (docs/design/ICON-PERSPECTIVE.md, sections 22, 24 and 27):

	I1  Installer: Haiku's box with a USB stick
	K1  CodyCam: a webcam on a foot
	W1  Network: Haiku's globe with a router
	D2  RemoteDesktop: one desktop on a screen and on a laptop
	S1  DriveSetup: Haiku's drive with a pie chart, the parts of the disk
	H2  Disks: Haiku's drive with an NVMe board and a USB stick
	T2  NetworkStatus: a network plug with Haiku's status light
	L2  BootManager: a disk with a power button
	K2  CharacterMap: four blocks with special characters

They are drawn on Haiku's floor axes with scripts/floor_icon.py. The box,
the globe and the drive are Haiku's own shapes, unchanged; the globe is only
scaled and placed. The screen is that of scripts/generate-screen-icons.py.

	python3 scripts/generate-modern-icons.py          write the icons
	python3 scripts/generate-modern-icons.py --check  fail when one differs

Each icon is the vector_icon of a copy of the program's Haiku rdef under
distro/rest/src/. The welcome screen's card "Install R5" has the Installer's
icon too (distro/rest/src/apps/firstbootprompt/BootPrompt.rdef). Disks is
R_RootIcon in Tracker's TrackerIcons.rdef. NetworkStatus also has a picture for
each of its five states in the Deskbar (NetworkStatusIcons.rdef); the light of
each is Haiku's.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import re
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
BOOT_PROMPT = "distro/rest/src/apps/firstbootprompt/BootPrompt.rdef"
TRACKER = "src/kits/tracker/TrackerIcons.rdef"
NETWORK_STATUS = "src/apps/networkstatus/NetworkStatus.rdef"
NETWORK_STATES = "src/apps/networkstatus/NetworkStatusIcons.rdef"
FONT = ROOT / "distro/fonts/manrope/manrope-bold.ttf"


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


info = _load("info_icons", "generate-info-icons.py")
screen = _load("screen_icons", "generate-screen-icons.py")
old = info.old
floor = info.floor
solid, linear, BLACK, SHADOW, IDENTITY = (floor.solid, floor.linear, floor.BLACK,
	floor.SHADOW, floor.IDENTITY)

METAL = ((236, 240, 246), (176, 184, 198))
METAL_L, METAL_R = (200, 206, 216), (118, 126, 140)
NECK_L, NECK_R = (150, 158, 172), (100, 108, 122)
DARK = ((96, 102, 114), (56, 61, 72))
DARK_L, DARK_R = (44, 48, 57), (24, 27, 33)
STICK_BOOT = (((120, 190, 255), (30, 110, 220)), (24, 88, 180), (14, 56, 124))
ANTENNA = ((70, 76, 88), (30, 33, 40))
ANTENNA_L = (60, 66, 78)
STICK = ((96, 168, 245), (40, 110, 210))
STICK_L, STICK_R = (30, 86, 170), (20, 60, 125)
PLUG = ((248, 250, 252), (188, 196, 208))
GREEN, AMBER = (120, 235, 60), (255, 184, 0)
INK = (60, 66, 78)
# the parts of the disk: light, colour, side
PARTS = (
	(0.42, (255, 214, 80), (240, 170, 10), (200, 130, 0)),
	(0.30, (110, 190, 255), (40, 120, 220), (16, 70, 160)),
	(0.28, (130, 220, 110), (60, 160, 60), (30, 110, 40)),
)


def haiku_icon(path: str) -> bytes:
	return info.icon_bytes(info.haiku_text(path))


def corners(*boxes):
	return [(u, v, h) for b in boxes for u in b[:2] for v in b[2:4] for h in b[4:]]


def lined_box(fl, box, top, left, right, width=floor.OUTLINE):
	"""A box with a black line of `width` round it."""
	outline = floor.grow(floor.hull([fl.p(*c) for c in corners(box)]), width)
	return [(outline, BLACK)] + old.box(fl, *box, top, left, right, outline=False)


# --- Installer --------------------------------------------------------------------

BOX_SHAPES, INSTALLER_SHAPES = 12, 17	# Haiku's box; after it the CD


def usb_stick(front, k) -> bytes:
	"""A USB stick, `k` times its size, its front corner at `front`."""
	fl = floor.Floor(front)
	line = 1.9
	W, L, H = 9 * k, 16 * k, 4.6 * k
	body = (0, W, 0, L, 0, H)
	plug = (1.6 * k, 7.4 * k, L, L + 7.5 * k, 0.8 * k, 3.8 * k)
	cast = corners((0, W, 0, L, 0, H + 4), plug[:4] + (0, 4 * k + 3))
	parts = [(fl.cast(cast), SHADOW)]
	# the two lines first, so body and plug read as one piece
	for box in (plug, body):
		parts.append((floor.grow(floor.hull([fl.p(*c) for c in corners(box)]), line), BLACK))
	parts += old.box(fl, *plug, PLUG, NECK_L, METAL_R, outline=False)
	for u in (2.9 * k, 4.9 * k):
		parts.append((info._flat(fl, u, L + 3 * k, u + 1.3 * k, L + 5 * k, plug[5]), solid(INK)))
	parts += old.box(fl, *body, STICK, STICK_L, STICK_R, outline=False)
	parts.append((info._flat(fl, 3 * k, 2 * k, 6 * k, 5 * k, H), solid((170, 255, 60))))
	return floor.icon(parts)


def installer() -> bytes:
	box = floor.subset(haiku_icon("haiku/src/apps/installer/Installer.rdef"),
		range(BOX_SHAPES), INSTALLER_SHAPES)
	return floor.icon((), [(box, IDENTITY), (usb_stick((40.0, 62.0), 1.2), IDENTITY)])


# --- CodyCam ----------------------------------------------------------------------

def codycam() -> bytes:
	fl = floor.Floor((44.5, 61.5))
	W, H, D, UP = 44.0, 15.0, 11.0, 12.0
	body = (0, W, 0, D, UP, UP + H)
	foot = (W * 0.18, W * 0.82, -3, D + 5, 0, 2.4)
	neck = (W * 0.42, W * 0.58, D * 0.3, D * 0.7, 2.4, UP)
	parts = [(fl.cast(corners(body, foot)), SHADOW)]
	parts += lined_box(fl, foot, METAL, METAL_L, METAL_R)
	parts += lined_box(fl, neck, METAL, NECK_L, NECK_R)
	parts += lined_box(fl, body, DARK, DARK_L, DARK_R)

	def round_(u, h, r):
		return [fl.p(x, 0, y) for x, y in old.circle(u, h, r, 36)]

	middle = UP + H / 2
	for u, h, r, colour in (
			(W / 2, middle, 5.2, NECK_L), (W / 2, middle, 4.5, (12, 14, 20)),
			(W / 2, middle, 3.3, (30, 60, 130)), (W / 2, middle, 1.8, (8, 10, 18)),
			(W / 2 + 1.4, middle + 1.5, 0.9, (235, 242, 255)), (6, middle, 1.2, GREEN)):
		parts.append((round_(u, h, r), solid(colour)))
	return floor.icon(parts)


# --- Network ----------------------------------------------------------------------

GLOBE_SHAPES, NET_SERVER_SHAPES = range(17, 21), 21	# before them the hand
GLOBE_MIDDLE = (32, 27)
# Haiku's line is 4 wide. The globe and the drive of Disks are made smaller and
# their line with them, so it is wider here: about 4.3 at the size they are drawn.
GLOBE_LINE, DRIVE_LINE = {0: 6}, {1: 5}


def globe(size: float, x: float, y: float):
	"""Haiku's globe, its middle at x, y."""
	data = floor.subset(haiku_icon("haiku/src/servers/net/net_server.rdef"),
		GLOBE_SHAPES, NET_SERVER_SHAPES)
	data = floor.restroked(data, GLOBE_LINE)
	return (data, floor.scaled(size, x - size * GLOBE_MIDDLE[0], y - size * GLOBE_MIDDLE[1]))


def network() -> bytes:
	fl = floor.Floor((36.0, 61.0))
	W, L, H, TOP = 32.0, 24.0, 6.0, 27.0
	body = (0, W, 0, L, 0, H)
	antennas = [(u, u + 2, L - 2, L, H, TOP) for u in (W - 5, 3)]
	parts = [(fl.cast(corners(body)), SHADOW), (fl.cast([(u, L - 1, h)
		for u in (4, 5.6) for h in (0, TOP)]), SHADOW)]
	for antenna in antennas:
		parts += lined_box(fl, antenna, ANTENNA, ANTENNA_L, DARK_R, 1.7)
	parts += lined_box(fl, body, METAL, METAL_L, METAL_R)
	for k, colour in enumerate((GREEN, GREEN, AMBER)):
		u = W - 5 - k * 4
		parts.append((fl.face([(u, 0, 2.2), (u + 2, 0, 2.2), (u + 2, 0, 4), (u, 0, 4)]),
			solid(colour)))
	return floor.icon(parts, [globe(0.72, 17, 24)])


# --- RemoteDesktop ----------------------------------------------------------------

def desktop(at, glass):
	"""A window with a yellow tab, in picture coordinates (0 to 512)."""
	rect = screen._rect
	return [(rect(at, 60, 70, 250, 130), BLACK), (rect(at, 60, 122, 420, 420), BLACK),
		(rect(at, 70, 80, 240, 126), solid(screen.YELLOW)),
		(rect(at, 70, 132, 410, 410), solid(screen.PAPER))]


def laptop(front, W, L, H, content) -> bytes:
	fl = floor.Floor(front)
	THICK, EDGE = 1.8, 1.5
	base = (0, W, 0, L, 0, THICK)
	lid = (0, W, L, L + 1.4, 1.0, H)
	parts = [(fl.cast(corners(base, lid)), SHADOW), (fl.box_outline(*lid), BLACK),
		(fl.box_outline(*base), BLACK)]
	parts += old.box(fl, *lid, METAL, screen.BEZEL, (120, 128, 142), outline=False)

	def at(x, y):
		return fl.p(W - EDGE - (W - 2 * EDGE) * x / 512, L,
			H - EDGE - (H - THICK - 2.4) * y / 512)

	glass = screen._rect(at, 0, 0, 512, 512)
	parts.append((glass, linear(glass, *screen.GLASS)))
	parts += content(at, glass)
	parts += old.box(fl, *base, METAL, METAL_L, METAL_R, outline=False)
	near, far = L * 0.42, L - EDGE		# the keys
	parts.append((info._flat(fl, 2.5, near, W - 2.5, far, THICK), solid(INK)))
	for row in range(3):
		v = near + (far - near) * (row + 0.5) / 3
		parts.append((info._flat(fl, 3.2, v - 0.25, W - 3.2, v + 0.25, THICK),
			solid((130, 138, 152))))
	parts.append((info._flat(fl, W * 0.35, 1.2, W * 0.65, L * 0.33, THICK), solid(NECK_L)))
	return floor.icon(parts)


def remotedesktop() -> bytes:
	return floor.icon((), [
		(screen.build_screen(screen.GLASS, False, desktop), floor.scaled(0.84, 11, 0)),
		(laptop((24.0, 62.0), 24.0, 13.0, 19.0, desktop), IDENTITY)])


# --- DriveSetup -------------------------------------------------------------------

def pie() -> bytes:
	"""A round slab in three colours on top of the drive."""
	fl = floor.Floor((32.5, 43.5))
	cu, cv, R, T, line = 13.0, 13.0, 12.0, 3.0, 1.4
	STEPS = 20
	rim = [fl.p(u, v, h) for u, v in old.circle(cu, cv, R, 48) for h in (0, T)]
	parts = [(floor.grow(floor.hull(rim), line), BLACK), (floor.hull(rim), solid(INK))]
	start = math.radians(20)
	slices = []
	for share, light, colour, side in PARTS:
		end = start + 2 * math.pi * share
		slices.append((old.circle(cu, cv, R, STEPS, start, end), light, colour, side))
		start = end
	for arc, _, _, side in slices:
		for (u0, v0), (u1, v1) in zip(arc, arc[1:]):
			# only the side towards the viewer
			if (u0 + u1) / 2 < cu or (v0 + v1) / 2 < cv:
				parts.append((fl.face([(u0, v0, 0), (u1, v1, 0), (u1, v1, T), (u0, v0, T)]),
					solid(side)))
	for arc, light, colour, _ in slices:
		top = [fl.p(cu, cv, T)] + [fl.p(u, v, T) for u, v in arc]
		parts.append((top, linear(top, light, colour)))
	return floor.icon(parts)


def drivesetup() -> bytes:
	drive = info.haiku_drive(haiku_icon(info.HAIKU_MOUNT_SERVER))
	return floor.icon((), [(drive, IDENTITY), (pie(), IDENTITY)])


# --- Disks ------------------------------------------------------------------------

def disks() -> bytes:
	drive = floor.restroked(info.mount_server(haiku_icon(info.HAIKU_MOUNT_SERVER)), DRIVE_LINE)
	return floor.icon((), [(drive, floor.scaled(0.86, 0.5, -0.8)),
		(usb_stick((45.0, 61.7), 1.0), IDENTITY)])


# --- NetworkStatus ----------------------------------------------------------------

LIGHT, NETWORK_STATUS_SHAPES = (7, 8), 9	# Haiku's status light
# how much of the cable each state shows, as parts of its length
CABLES = {
	"kNetworkStatusNoDevice": (),
	"kNetworkStatusNoConnection": ((0, 0.2), (0.78, 1)),
	"kNetworkStatusNoSettings": ((0, 1),),
	"kNetworkStatusConnecting": ((0, 1),),
	"kNetworkStatusReady": ((0, 1),),
}
PLUG_BODY = ((250, 252, 255), (190, 200, 214))
CABLE = (60, 140, 235)


def _tube(points, width):
	"""A line of `width` through `points`, with round ends."""
	left, right = [], []
	for i, (x, y) in enumerate(points):
		(ax, ay), (bx, by) = points[max(i - 1, 0)], points[min(i + 1, len(points) - 1)]
		length = math.dist((ax, ay), (bx, by))
		nx, ny = -(by - ay) / length * width / 2, (bx - ax) / length * width / 2
		left.append((x + nx, y + ny))
		right.append((x - nx, y - ny))
	ends = []
	for (x, y), (ax, ay) in ((points[-1], left[-1]), (points[0], right[0])):
		start = math.atan2(ay - y, ax - x)
		ends.append(old.circle(x, y, width / 2, 12, start, start - math.pi))
	return left + ends[0] + right[::-1] + ends[1]


def network_plug(light: bytes, cables) -> bytes:
	"""A plug with Haiku's status light; `cables` as in CABLES."""
	fl = floor.Floor((33.5, 57.0))
	W, L, H = 17.0, 21.0, 13.0
	body = (0, W, 0, L, 0, H)
	boot = (3, W - 3, L, L + 9, 2, H - 2)
	parts = [(fl.cast(corners(body, boot)), SHADOW)]
	x, y = fl.p(W / 2, L + 8, H / 2)
	bend = ((x, y), (x + 9, y - 7), (57, 20), (55, 7))
	for width, fill in ((8.4, BLACK), (4.6, solid(CABLE))):
		for first, last in cables:
			line = []
			for i in range(13):
				t = first + (last - first) * i / 12
				weights = ((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3)
				line.append(tuple(sum(w * p[k] for w, p in zip(weights, bend)) for k in (0, 1)))
			parts.append((_tube(line, width), fill))
	parts += lined_box(fl, boot, *STICK_BOOT)
	parts += lined_box(fl, body, PLUG_BODY, (206, 214, 226), (130, 140, 156))
	for k in range(6):		# the contacts, on top and down the front
		u = 1.7 + k * 2.45
		parts.append((info._flat(fl, u, 1, u + 1.5, 8, H), solid((232, 176, 40))))
		parts.append((fl.face([(u, 0, H - 5), (u + 1.5, 0, H - 5), (u + 1.5, 0, H - 0.6),
			(u, 0, H - 0.6)]), solid((190, 134, 20))))
	parts.append((info._flat(fl, W / 2 - 3, 11, W / 2 + 3, L - 1.5, H), solid((150, 162, 180))))
	return floor.icon(parts, [(floor.subset(light, LIGHT, NETWORK_STATUS_SHAPES), IDENTITY)])


# --- BootManager ------------------------------------------------------------------

DISK = (0, 32, 0, 39.1, 0, 10.7)
DISK_TOP, DISK_L, DISK_R = ((255, 255, 255), (212, 218, 228)), (206, 211, 219), (132, 138, 150)
DISK_LED = (70, 210, 80)
POWER_EDGE, POWER = (14, 96, 200), ((96, 178, 255), (20, 110, 220))
WHITE = (255, 255, 255)


def bootmanager() -> bytes:
	fl = floor.Floor((32.3, 59.4))
	_, w, _, l, _, h = DISK
	parts = [(fl.cast(corners(DISK)), SHADOW)]
	parts += lined_box(fl, DISK, DISK_TOP, DISK_L, DISK_R)
	parts.append((fl.face([(4.7, 0, 3.6), (8.3, 0, 3.6), (8.3, 0, 5.9), (4.7, 0, 5.9)]),
		solid(DISK_LED)))

	def arc(r, first=0, last=348):
		return [fl.p(w / 2 + r * math.cos(math.radians(a)),
			l / 2 + r * math.sin(math.radians(a)), h) for a in range(first, last + 1, 12)]

	button = arc(13)
	parts += [(arc(14.4), solid(POWER_EDGE)), (button, linear(button, *POWER)),
		(arc(8.6, 126, 414) + arc(5.6, 126, 414)[::-1], solid(WHITE)),
		(fl.face([(w / 2 + u, l / 2 + v, h) for u, v in ((-1.5, -0.6), (1.5, -0.6),
			(1.5, 10), (-1.5, 10))]), solid(WHITE))]
	return floor.icon(parts)


# --- CharacterMap -----------------------------------------------------------------

BLOCK, BLOCK_GAP, BLOCK_HEIGHT = 17.1, 1.6, 4.5
# The character, its colour, the top and the place in the square, far to near
BLOCKS = (
	("\u00c5", (60, 50, 20), ((255, 214, 70), (250, 180, 20)), (1, 1)),
	("\u00a5", WHITE, ((120, 196, 255), (30, 124, 226)), (0, 1)),
	("\u00e9", WHITE, ((255, 150, 140), (226, 62, 70)), (1, 0)),
	("&", WHITE, ((150, 224, 130), (52, 166, 70)), (0, 0)),
)
# The yen sign, in the font's units: Manrope has no simple glyph of it
YEN = (
	[(0, 1000), (180, 1000), (360, 640), (540, 1000), (720, 1000), (445, 480),
		(445, 0), (275, 0), (275, 480)],
	[(90, 470), (630, 470), (630, 340), (90, 340)],
	[(90, 270), (630, 270), (630, 140), (90, 140)],
)


def character(char: str) -> list:
	"""The shapes of `char`, each a list of contours; a contour the other way
	round is a hole. Manrope's letters with accents are composite glyphs, which
	floor.Font does not read, so the ring and the accent are drawn here."""
	if char == "\u00a5":
		return [[contour] for contour in YEN]
	letter = {"\u00c5": "A", "\u00e9": "e"}.get(char, char)
	contours = floor.Font(FONT).contours(letter)
	x0, x1 = (f(x for c in contours for x, _ in c) for f in (min, max))
	y0, top = (f(y for c in contours for _, y in c) for f in (min, max))
	middle, height = (x0 + x1) / 2, top - y0
	turn = -1 if floor.area(contours[0]) < 0 else 1
	if char == "\u00c5":
		def circle(r, way):
			return [(middle + r * height * math.cos(way * math.pi * i / 8),
				top + (0.17 + r * math.sin(way * math.pi * i / 8)) * height)
				for i in range(16)]
		contours += [circle(0.17, turn), circle(0.075, -turn)]
	elif char == "\u00e9":
		contours.append([(middle + x * height, top + y * height) for x, y in
			((-0.10, 0.12), (0.10, 0.12), (0.36, 0.42), (0.10, 0.42))][::turn])
	return [contours]


def print_on(fl, char: str, colour, u: float, v: float) -> bytes:
	"""`char` on top of the block at u, v, as large as fits, as an icon."""
	shapes = character(char)
	points = [p for contours in shapes for contour in contours for p in contour]
	(x0, x1), (y0, y1) = ((min(axis), max(axis)) for axis in zip(*points))
	size = min(0.6 * BLOCK / (x1 - x0), 0.72 * BLOCK / (y1 - y0))
	gear = floor._gear
	paths, users = [], []
	for contours in shapes:
		users.append(range(len(paths), len(paths) + len(contours)))
		for contour in contours:
			paths.append(gear.path_bytes([fl.p(u + BLOCK / 2 - (x - (x0 + x1) / 2) * size,
				v + BLOCK / 2 + (y - (y0 + y1) / 2) * size, BLOCK_HEIGHT) for x, y in contour]))
	return (b"ncif\x01" + gear.style_bytes(solid(colour)) + bytes([len(paths)])
		+ b"".join(paths) + bytes([len(users)])
		+ b"".join(bytes([10, 0, len(own), *own, 0]) for own in users))


def charactermap() -> bytes:
	fl = floor.Floor((35.3, 56.2))
	side = 2 * BLOCK + BLOCK_GAP
	parts = [(fl.cast(corners((0, side, 0, side, 0, BLOCK_HEIGHT))), SHADOW)]
	lines, faces, letters = [], [], []
	for char, ink, top, (i, j) in BLOCKS:
		u, v = i * (BLOCK + BLOCK_GAP), j * (BLOCK + BLOCK_GAP)
		left, right = (tuple(int(c * f) for c in top[1]) for f in (0.82, 0.62))
		line, *sides = lined_box(fl, (u, u + BLOCK, v, v + BLOCK, 0, BLOCK_HEIGHT),
			top, left, right)
		lines.append(line)
		faces += sides
		letters.append((print_on(fl, char, ink, u, v), IDENTITY))
	return floor.icon(parts + lines + faces, letters)


# --- writing ----------------------------------------------------------------------

HAIKU = "Haiku, Inc."
ICONS = (
	(installer, "apps/installer/Installer.rdef", (HAIKU,),
		"Haiku's box with R5's USB stick, in place of the CD"),
	(codycam, "apps/codycam/CodyCam.rdef", (), "A webcam on a foot"),
	(network, "preferences/network/Network.rdef", (HAIKU,), "Haiku's globe with R5's router"),
	(remotedesktop, "apps/remotedesktop/RemoteDesktop.rdef", (),
		"One desktop on a screen and on a laptop"),
	(drivesetup, "apps/drivesetup/DriveSetup.rdef", (HAIKU,),
		"Haiku's drive with R5's pie chart"),
	(bootmanager, "apps/bootmanager/BootManager.rdef", (), "A disk with a power button"),
	(charactermap, "apps/charactermap/CharacterMap.rdef", (),
		"Four blocks with special characters"),
)

# Above a copy of a Haiku file that has a header of its own
OWN_HEADER = """/*
 * SPDX-License-Identifier: MIT
 *
 * {where}, copied into R5; Haiku's header follows. The program
 * icon is R5's, in the MIT snippet below.
 */

"""


def opening(holders, what: str, script: str = "generate-modern-icons.py",
		day: str = "22 Dec 2026") -> str:
	return ("// SPDX-SnippetBegin\n"
		f"// SPDX-SnippetCopyrightText: {info.R5}\n"
		+ "".join(f"// SPDX-SnippetCopyrightText: {holder}\n" for holder in holders)
		+ "// SPDX-License-Identifier: MIT\n"
		f"// {what}\n// (owner, {day}). Written by scripts/{script}; do\n"
		"// not edit the bytes by hand.\n")


def wanted_text(path: pathlib.Path, haiku: str, data: bytes, holders, what: str,
		**made) -> str:
	if path.is_file():
		text = path.read_text(encoding="utf-8")
	else:
		text = info.haiku_text(haiku)
		own = "copyright" in text[:text.find("resource")].lower()
		text = (OWN_HEADER if own else screen.HAIKU_HEADER).format(where=haiku) + text.lstrip("\n")
	text = text.replace("resource vector_icon array {", "resource vector_icon {")
	block = (opening(holders, what, **made) + "resource vector_icon {\n" + floor.quoted(data)
		+ "\n};\n// SPDX-SnippetEnd\n")
	if "resource vector_icon {" in text:
		text = floor.replace_icon(text, block, path.name)
	else:		# a program of R5's that had no icon
		text = text.rstrip("\n") + "\n\n" + block
	# Haiku's files have spaces at some line ends; git diff --check refuses them
	return "\n".join(line.rstrip() for line in text.rstrip("\n").split("\n")) + "\n"


def named_icon(text: str, head: str, data: bytes, holders, what: str, **made) -> str:
	"""`text` with the icon of the resource line `head` replaced."""
	head += "\n"
	new, count = re.subn(
		r"(?:^// SPDX-SnippetBegin\n(?:^//[^\n]*\n)+)?^" + re.escape(head)
		+ r".*?^\};\n(?:^// SPDX-SnippetEnd\n)?",
		lambda _: opening(holders, what, **made) + head + floor.quoted(data)
			+ "\n};\n// SPDX-SnippetEnd\n", text, count=1, flags=re.S | re.M)
	if count != 1:
		raise SystemExit(f"no icon {head.strip()}")
	return new


def other_files() -> dict:
	"""The files where the icon is not the program's vector_icon."""
	path = ROOT / BOOT_PROMPT
	_, _, holders, what = ICONS[0]
	files = {path: named_icon(path.read_text(encoding="utf-8"),
		"resource(2, \"Installer\") #'VICN' array {", installer(), holders, what)}

	# the copy itself: generate-print-icons.py writes its printers
	path = ROOT / "distro/desktop" / TRACKER
	files[path] = named_icon(path.read_text(encoding="utf-8"),
		"resource(R_RootIcon) #'VICN' array {", disks(), (HAIKU,),
		"Disks: Haiku's drive with R5's NVMe board and USB stick, in place\n"
		"// of the floppy disk and the CD")

	what = "A network plug with Haiku's status light, in place of the tower\n// computer"
	light = haiku_icon("haiku/" + NETWORK_STATUS)
	path = ROOT / "distro/rest" / NETWORK_STATUS
	files[path] = wanted_text(path, "haiku/" + NETWORK_STATUS,
		network_plug(light, CABLES["kNetworkStatusReady"]), (HAIKU,), what)

	text = info.haiku_text("haiku/" + NETWORK_STATES)
	for state, cables in CABLES.items():
		head = f"resource({state}) #'VICN' array {{"
		start = text.index(head)
		light = bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]+)"',
			text[start:text.index("};", start)])))
		text = named_icon(text, head, network_plug(light, cables), (HAIKU,), what)
	files[ROOT / "distro/rest" / NETWORK_STATES] = "\n".join(
		line.rstrip() for line in text.rstrip("\n").split("\n")) + "\n"
	return files


def main() -> int:
	check = "--check" in sys.argv[1:]
	wanted = other_files()
	for make, file, holders, what in ICONS:
		path = ROOT / "distro/rest/src" / file
		data = make()
		wanted[path] = wanted_text(path, "haiku/src/" + file, data, holders, what)
	status = 0
	for path, text in wanted.items():
		name = path.relative_to(ROOT).as_posix()
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{name}: " + ("current" if live == text
				else "differs; run scripts/generate-modern-icons.py"))
			status |= live != text
			continue
		path.parent.mkdir(parents=True, exist_ok=True)
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{name}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
