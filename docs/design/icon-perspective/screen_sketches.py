# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""A flat screen, and Personalization on it, round 1 (owner, 20 Dec 2026).

The owner finds Personalization's icon in Settings (Haiku's Appearance
glasses) childish, and Haiku's Screen icon (a CRT monitor) too old. Two
icons: a flat screen on a stand, drawn like R5's other program icons
(Haiku's floor axes, the black line, one shadow), and Personalization as
that screen with something in it.

	F1  the flat screen, a blue picture on it (for Screen, Display, System)
	F2  Personalization: Icon-O-Matic's sheet in the screen
	F3  Personalization: a window with a yellow tab in the screen
	F4  Personalization: the yellow tab window with colour swatches

	py docs/design/icon-perspective/screen_sketches.py
"""

from PIL import Image, ImageDraw

import measure_icons as mi
from writan_sketches import LINE_WIDTH, Scene, band, black
from patience_sketches import sheet
from pebble_sketches import SOURCE, _warp

PANEL = [(0.0, (70, 76, 88, 255)), (1.0, (30, 33, 40, 255))]
PANEL_SIDE = (20, 22, 26, 255)
PANEL_EDGE = (110, 116, 128, 255)
STAND = [(0.0, (236, 240, 246, 255)), (1.0, (160, 168, 182, 255))]
STAND_SIDE = (130, 138, 152, 255)
STAND_DARK = (104, 110, 124, 255)
YELLOW = (255, 203, 0)

W, H0, H1, D = 42.0, 12.0, 40.0, 2.6		# panel: across, bottom, top, thick
INSET = 1.8


def picture(content):
	"""The screen's picture as a SOURCE square (stretched onto the glass)."""
	img = Image.new("RGBA", (SOURCE, SOURCE))
	d = ImageDraw.Draw(img)
	for y in range(SOURCE):
		t = y / SOURCE
		d.line([(0, y), (SOURCE, y)], fill=(int(60 + 80 * t), int(150 + 40 * t), 255, 255))
	# a soft wave across the bottom, as the wallpaper
	d.ellipse([-SOURCE * 0.3, SOURCE * 0.62, SOURCE * 1.3, SOURCE * 1.6], fill=(40, 110, 230, 255))
	if content:
		content(img)
	return img


def iom(img):
	icon = mi.parse(mi.load("haiku/src/apps/icon-o-matic/Icon-O-Matic.rdef", None))
	# the screen is 40 by 29 units: draw the icon narrower so it stays round
	side = int(SOURCE * 0.78)
	im = mi.render(icon, side).resize((int(side * 29 / 40.6), side), Image.LANCZOS)
	img.alpha_composite(im, ((SOURCE - im.width) // 2, (SOURCE - side) // 2 + 10))


def window(swatches):
	def draw(img):
		d = ImageDraw.Draw(img)
		x0, y0, x1, y1 = 70, 150, 450, 430
		d.rectangle([x0 + 8, y0 + 10, x1 + 8, y1 + 10], fill=(0, 0, 0, 70))
		d.rectangle([x0, y0, x1, y1], fill=(250, 250, 252, 255), outline=(40, 40, 40, 255), width=6)
		d.rectangle([x0, y0 - 70, x0 + 230, y0], fill=YELLOW + (255,), outline=(40, 40, 40, 255), width=6)
		if swatches:
			colours = [(0, 132, 255), (255, 184, 0), (230, 70, 70), (60, 170, 100), (150, 90, 210), (40, 44, 52)]
			for i, c in enumerate(colours):
				cx, cy = x0 + 40 + (i % 3) * 120, y0 + 40 + (i // 3) * 120
				d.rectangle([cx, cy, cx + 90, cy + 90], fill=c + (255,), outline=(40, 40, 40, 255), width=4)
	return draw


def screen(content):
	def draw(size):
		sc = Scene(size, (43, 61))
		# the foot on the floor and the neck behind the panel
		sc.box_shadow(9, 33, -2, 16, H1 * 0.55)
		sc.box(11, 31, 0, 14, 0, 1.6, STAND, STAND_SIDE, STAND_DARK)
		sc.box(18, 24, 5, 8, 1.6, H0 + 4, STAND, STAND_SIDE, STAND_DARK)
		sc.shadow([(u, v, h) for u in (0, W) for v in (0, D) for h in (H0, H1)])
		# the panel, its face toward the left (v = 0)
		sc.box(0, W, 0, D, H0, H1, PANEL, PANEL_SIDE, PANEL_EDGE)
		glass = _warp(sc, picture(content),
			lambda x, y: (W - INSET - (W - 2 * INSET) * x, -0.01, H1 - INSET - (H1 - H0 - 2 * INSET - 1.2) * y))
		sc.s.img.alpha_composite(glass)
		black(sc, band(sc.s.silhouette, LINE_WIDTH))
		return sc.s.done(wrench=False)
	return draw


SKETCHES = [
	("F1 flat screen", screen(None)),
	("F2 Icon-O-Matic", screen(iom)),
	("F3 yellow tab", screen(window(False))),
	("F4 tab + colours", screen(window(True))),
]


def main():
	now = [(n, mi.parse(mi.load(p, None))) for n, p in (
		("Screen (now)", "haiku/src/preferences/screen/Screen.rdef"),
		("Appearance (now)", "haiku/src/preferences/appearance/Appearance.rdef"))]
	sheet([(n, (lambda ic: lambda z: mi.render(ic, z))(ic)) for n, ic in now] + SKETCHES, "screen-round1")


if __name__ == "__main__":
	main()
