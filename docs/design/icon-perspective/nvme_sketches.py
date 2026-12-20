# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""NVMe drive icon, round 1 (owner, 20 Dec 2026).

Today an NVMe drive shows Haiku's hard disk icon: the NVMe driver hands
out the same kDriveIcon as the other disk drivers (nvme_disk.cpp,
B_GET_VECTOR_ICON). The owner asked for an NVMe icon of its own, drawn
like the program icons (ICON-PERSPECTIVE.md): Haiku's floor axes, light
from the upper left, a round black line of 2.0 units, one flat shadow on
the floor straight to the right.

An M.2 2280 drive: a board of 22 by 80 mm with its gold contacts and key
notch at one end, the half-round screw notch at the other, a controller
and memory chips, a label.

	N1  the drive lying on the floor, black board, white label with "NVMe"
	N2  the same, green board, chips shown, a small label
	N3  with an aluminium heat spreader over it
	N4  the drive lying across the icon, short and wide, R5 blue label

	py docs/design/icon-perspective/nvme_sketches.py
"""

import math
import pathlib

from PIL import Image, ImageChops, ImageDraw

import measure_icons as mi
from writan_sketches import LINE_WIDTH, REACH, RISE, U, V, Scene, band, black, ramp
from patience_sketches import own_mask, sheet
from doubles_sketches import text_on_top
from gear_sketches import hull

OUT = pathlib.Path(__file__).resolve().parent

BLACK_PCB = [(0.0, (70, 76, 86, 255)), (1.0, (28, 32, 38, 255))]
BLACK_SIDE = (18, 20, 24, 255)
GREEN_PCB = [(0.0, (60, 150, 90, 255)), (1.0, (24, 96, 54, 255))]
GREEN_SIDE = (16, 70, 38, 255)
CHIP = [(0.0, (60, 64, 72, 255)), (1.0, (22, 24, 28, 255))]
CHIP_SIDE = (10, 10, 12, 255)
GOLD = (222, 176, 60, 255)
LABEL = [(0.0, (255, 255, 255, 255)), (1.0, (0xE6, 0xEC, 0xF4, 255))]
BLUE_LABEL = [(0.0, (0x9C, 0xC8, 0xFF, 255)), (1.0, (0x00, 0x6A, 0xD6, 255))]
ALU = [(0.0, (236, 240, 246, 255)), (1.0, (150, 160, 174, 255))]
ALU_SIDE = (118, 126, 140, 255)
SLATE = (0x33, 0x41, 0x55, 255)


def finish(sc, parts=()):
	for mask in parts:
		black(sc, band(mask, LINE_WIDTH))
	black(sc, band(sc.s.silhouette, LINE_WIDTH))
	return sc.s.done(wrench=False)


def board(sc, W, L, T, pcb, side):
	"""The board: u across (W), v along (L), the contacts at v = 0 (in
	front), the screw notch at v = L. Returns its top height."""
	sc.box_shadow(0, W, 0, L, T + 1.5)
	sc.box(0, W, 0, L, 0, T, pcb, side, side)
	# gold contacts on the top at the front end, with the key notch
	notch = W * 0.28
	for k in range(int(W / 1.3)):
		u = 0.6 + k * 1.3
		if notch - 0.8 < u < notch + 1.0:
			continue
		sc.s.poly([sc.p(u, 0.2, T), sc.p(u + 0.75, 0.2, T), sc.p(u + 0.75, 4, T), sc.p(u, 4, T)], GOLD, body=False)
	# the key notch, cut in the front edge: the floor shows through
	sc.s.poly([sc.p(notch - 0.6, 0, T), sc.p(notch + 0.8, 0, T), sc.p(notch + 0.8, 3.2, T), sc.p(notch - 0.6, 3.2, T)],
		(0, 0, 0, 0) if False else side, body=False)
	# the screw notch at the far end: a half round of the floor colour
	cx = W / 2
	pts = [sc.p(cx + 2.2 * math.cos(t), L - 2.2 * math.sin(t), T) for t in [math.pi * i / 12 for i in range(13)]]
	sc.s.poly(pts, side, body=False)
	return T


def chip(sc, u0, v0, w, l, h0, h=1.2, fill=CHIP, side=CHIP_SIDE):
	sc.box(u0, u0 + w, v0, v0 + l, h0, h0 + h, fill, side, side)
	return own_mask(sc, hull([sc.p(u, v, z) for u in (u0, u0 + w) for v in (v0, v0 + l) for z in (h0, h0 + h)]))


def label(sc, u0, v0, w, l, h, fill, text, ink):
	sc.s.poly([sc.p(u0, v0, h), sc.p(u0 + w, v0, h), sc.p(u0 + w, v0 + l, h), sc.p(u0, v0 + l, h)],
		ramp(0, 64, fill), body=False)
	if text:
		text_on_top(sc, text, u0, v0, w, l, h, ink, scale=0.9)


def n1(size):
	sc = Scene(size, (22, 60))
	W, L, T = 15.0, 50.0, 2.4
	board(sc, W, L, T, BLACK_PCB, BLACK_SIDE)
	label(sc, 1.5, 7, W - 3, L - 14, T + 0.1, LABEL, "NVMe", SLATE)
	return finish(sc)


def n2(size):
	sc = Scene(size, (22, 60))
	W, L, T = 15.0, 50.0, 2.4
	board(sc, W, L, T, GREEN_PCB, GREEN_SIDE)
	masks = [chip(sc, 3, 8, 9, 9, T)]
	masks.append(chip(sc, 2, 21, 11, 12, T))
	masks.append(chip(sc, 2, 36, 11, 12, T))
	label(sc, 2.6, 22.5, 8.8, 9, T + 1.25, LABEL, "", SLATE)
	return finish(sc, masks)


def n3(size):
	sc = Scene(size, (22, 60))
	W, L, T = 15.0, 50.0, 2.4
	board(sc, W, L, T, BLACK_PCB, BLACK_SIDE)
	# the heat spreader: a low aluminium block with fins along v
	H = 3.2
	sc.box(0.8, W - 0.8, 6, L - 4, T, T + H, ALU, (200, 206, 216, 255), ALU_SIDE)
	for k in range(1, 5):
		u = 0.8 + k * (W - 1.6) / 5
		sc.s.line(sc.p(u, 7, T + H), sc.p(u, L - 5, T + H), 0.7, (130, 140, 156, 255))
	label(sc, 3, 18, W - 6, 18, T + H + 0.05, BLUE_LABEL, "NVMe", (255, 255, 255, 255))
	spreader = own_mask(sc, hull([sc.p(u, v, z) for u in (0.8, W - 0.8) for v in (6, L - 4) for z in (T, T + H)]))
	return finish(sc, [spreader])


def n4(size):
	sc = Scene(size, (44, 58))
	# along u instead: the contacts toward the lower right
	W, L, T = 46.0, 15.0, 2.4
	sc.box_shadow(0, W, 0, L, T + 1.5)
	sc.box(0, W, 0, L, 0, T, BLACK_PCB, BLACK_SIDE, BLACK_SIDE)
	notch = L * 0.28
	for k in range(int(L / 1.3)):
		v = 0.6 + k * 1.3
		if notch - 0.8 < v < notch + 1.0:
			continue
		sc.s.poly([sc.p(0.2, v, T), sc.p(4, v, T), sc.p(4, v + 0.75, T), sc.p(0.2, v + 0.75, T)], GOLD, body=False)
	label(sc, 7, 1.5, W - 14, L - 3, T + 0.1, BLUE_LABEL, "", None)
	# the label's text along u: reuse the texture, turned: write it on a
	# square part of the label
	text_on_top(sc, "R5", 22, 1.5, 12, 12, T + 0.1, (255, 255, 255, 255), scale=0.8)
	return finish(sc)


SKETCHES = [("N1 black, label", n1), ("N2 green, chips", n2), ("N3 heat spreader", n3), ("N4 across", n4)]


def main():
	disk = mi.parse(mi.load("haiku/src/kits/tracker/TrackerIcons.rdef",
		"3, \"BEOS:L:application/x-vnd.Be-volume\""))
	sheet([("Hard disk (NVMe now)", lambda z: mi.render(disk, z))] + SKETCHES, "nvme-round1")



# --- round 2: N2 and N3, wider -------------------------------------------------
# The owner is between N2 and N3. Both thin at 16 and 32 px, so here the
# board is wider and shorter than a real 2280 drive (as Haiku's icons
# widen small things), and a mix: the green board under the heat spreader.

def green_chips(W, L, T, front):
	def draw(size):
		sc = Scene(size, front)
		board(sc, W, L, T, GREEN_PCB, GREEN_SIDE)
		m = W * 0.14
		masks = [chip(sc, m + 1, 7, W - 2 * m - 2, W * 0.55, T)]
		step = (L - 7 - W * 0.55 - 6) / 2
		for k in range(2):
			v = 7 + W * 0.55 + 2 + k * (step + 1)
			masks.append(chip(sc, m, v, W - 2 * m, step - 1, T))
		v = 7 + W * 0.55 + 2
		label(sc, m + 1, v + 1, W - 2 * m - 2, step - 3, T + 1.25, LABEL, "", SLATE)
		return finish(sc, masks)
	return draw


def spreader(W, L, T, front, pcb, side, text="NVMe", with_label=True):
	def draw(size):
		sc = Scene(size, front)
		board(sc, W, L, T, pcb, side)
		H = 3.2
		sc.box(0.8, W - 0.8, 6, L - 4, T, T + H, ALU, (200, 206, 216, 255), ALU_SIDE)
		for k in range(1, 5):
			u = 0.8 + k * (W - 1.6) / 5
			sc.s.line(sc.p(u, 7, T + H), sc.p(u, L - 5, T + H), 0.7, (130, 140, 156, 255))
		if with_label:
			label(sc, 3, 14, W - 6, L - 24, T + H + 0.05, BLUE_LABEL, text or "", (255, 255, 255, 255))
		mask = own_mask(sc, hull([sc.p(u, v, z) for u in (0.8, W - 0.8) for v in (6, L - 4) for z in (T, T + H)]))
		return finish(sc, [mask])
	return draw


ROUND2 = [
	("N2 round 1", n2),
	("N2b wider", green_chips(20.0, 44.0, 2.4, (24, 60))),
	("N3 round 1", n3),
	("N3b wider", spreader(20.0, 44.0, 2.4, (24, 60), BLACK_PCB, BLACK_SIDE)),
	("N5 green + spreader", spreader(20.0, 44.0, 2.4, (24, 60), GREEN_PCB, GREEN_SIDE)),
]


def round2():
	sheet(ROUND2, "nvme-round2")


N5_PLAIN = spreader(20.0, 44.0, 2.4, (24, 60), GREEN_PCB, GREEN_SIDE, text=None)
N5_BARE = spreader(20.0, 44.0, 2.4, (24, 60), GREEN_PCB, GREEN_SIDE, with_label=False)


def chosen():
	"""The owner's choice (20 Dec 2026): N5 without the NVMe text."""
	disk = mi.parse(mi.load("haiku/src/kits/tracker/TrackerIcons.rdef",
		"3, \"BEOS:L:application/x-vnd.Be-volume\""))
	sheet([("Hard disk (NVMe now)", lambda z: mi.render(disk, z)), ("N5", ROUND2[4][1]),
		("N5 without text", N5_PLAIN), ("N5 without label", N5_BARE)], "nvme-n5")


if __name__ == "__main__":
	main()
	round2()
	chosen()
