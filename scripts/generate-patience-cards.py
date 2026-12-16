#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the card faces and the icon of Patience (docs/design/
PATIENCE.md, "Third-party").

The faces are the English pattern playing cards by Dmitry Fomin, Wikimedia
Commons, CC0 1.0 (File:English_pattern_playing_cards_deck.svg; licence
checked on the file page on 15 Dec 2026). That is one SVG of 2.5 MB with
all 52 cards, 13 columns (ace to king) by 4 rows (spades, hearts,
diamonds, clubs), each card 360 by 540 on a pitch of 390 by 570 from
(30, 30), on a green ground.

The SVG is not in the repository: it is the upstream source and is fetched
once (--fetch, one request) into generated/patience/, where it is checked
against the SHA-1 Wikimedia lists for it. This script renders it with
rsvg-convert at twice the size it keeps, cuts the 52 cards without the
green ground and the black outline, rounds their corners with alpha, and
writes one atlas, distro/apps/patience/cards.png (13 x 4 cards of
CARD_WIDTH by CARD_HEIGHT, with a palette of 256 colours). Patience
carries that PNG as a resource and scales it to the size a card is shown.
Nothing is edited by hand.

It also writes the vector_icon of distro/apps/patience/Patience.rdef: two
cards, an R5 blue back with its white inner edge behind a white face with
a red heart. R5's own drawing, MIT.

--check compares instead of writing: the icon byte for byte, the atlas by
its pixels (a newer rsvg may move an edge by a step of grey; up to 1 in
1000 pixels may differ by up to 24). Exit 1 when either differs. The pixel
comparison needs the SVG in generated/patience/ (--fetch once). Without it
--check still checks the icon and the form of the committed atlas (its
size, the palette, a transparent corner and an opaque middle on every
card) and says that the pixels were not compared. Needs Pillow, and
rsvg-convert for the pixels (run it in WSL).
"""
from __future__ import annotations

import hashlib
import importlib.util
import math
import pathlib
import subprocess
import sys
import tempfile
import urllib.request

from PIL import Image, ImageChops, ImageDraw

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
APP = ROOT / "distro" / "apps" / "patience"
ATLAS = APP / "cards.png"
APP_RDEF = APP / "Patience.rdef"
CACHE = ROOT / "generated" / "patience"
SOURCE_NAME = "English_pattern_playing_cards_deck.svg"
SOURCE_URL = ("https://upload.wikimedia.org/wikipedia/commons/8/81/"
	+ SOURCE_NAME)
SOURCE_SHA1 = "6eed42d35d5320d0ae8466357d46af9b79667079"
SOURCE_WIDTH = 5100
	# the nominal size of the SVG: 5100 by 2310

# The deck's grid, in the SVG's own units.
GRID_ORIGIN = 30
PITCH_X = 390
PITCH_Y = 570
CARD_W = 360
CARD_H = 540
OUTLINE = 2.0
	# the black outline and its anti-aliasing, cut off on every side

# What the atlas keeps: twice the width a card usually has on screen.
CARD_WIDTH = 240
CARD_HEIGHT = 360
OPAQUE_FROM = 240
	# a palette entry this opaque is made fully opaque
CORNER = 0.075
	# the corner radius as a share of the width (Doubles' 6 on 80)
SUPERSAMPLE = 2


def load_icons():
	spec = importlib.util.spec_from_file_location("writan_icons",
		SCRIPTS / "generate-writan-icons.py")
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


# --- The card faces ----------------------------------------------------------

def source_path(fetch: bool, required: bool = True) -> pathlib.Path | None:
	path = CACHE / SOURCE_NAME
	if not path.is_file():
		if not fetch:
			if not required:
				return None
			raise SystemExit(f"missing {path}; run with --fetch once")
		CACHE.mkdir(parents=True, exist_ok=True)
		# One request with a generic client name; Wikimedia limits fast
		# clients, so when it refuses, wait minutes before the next try.
		request = urllib.request.Request(SOURCE_URL,
			headers={"User-Agent": "R5-card-generator/1.0 (build script)"})
		with urllib.request.urlopen(request, timeout=120) as answer:
			data = answer.read()
		# Checked before it gets its name: a broken download never stands
		# where the next run would take it for the source.
		digest = hashlib.sha1(data).hexdigest()
		if digest != SOURCE_SHA1:
			raise SystemExit(f"{SOURCE_URL}: SHA-1 {digest}, expected "
				f"{SOURCE_SHA1}; nothing was kept")
		with tempfile.NamedTemporaryFile(dir=CACHE, delete=False,
				suffix=".part") as part:
			part.write(data)
		pathlib.Path(part.name).replace(path)
	digest = hashlib.sha1(path.read_bytes()).hexdigest()
	if digest != SOURCE_SHA1:
		raise SystemExit(f"{path}: SHA-1 {digest}, expected {SOURCE_SHA1}")
	return path


def atlas_form_problems(path: pathlib.Path) -> list[str]:
	"""What is wrong with the form of the committed atlas, without the SVG:
	the size CardArt expects, a palette with transparency, and on every
	card a transparent outer corner and an opaque middle."""
	problems = []
	image = Image.open(path)
	if image.size != (13 * CARD_WIDTH, 4 * CARD_HEIGHT):
		return [f"{path.name}: {image.size}, expected "
			f"{(13 * CARD_WIDTH, 4 * CARD_HEIGHT)}"]
	if image.mode != "P" or "transparency" not in image.info:
		problems.append(f"{path.name}: not a palette PNG with transparency")
	rgba = image.convert("RGBA")
	for row in range(4):
		for column in range(13):
			left = column * CARD_WIDTH
			top = row * CARD_HEIGHT
			if rgba.getpixel((left, top))[3] != 0:
				problems.append(f"{path.name}: card {row},{column} has no "
					"round corner")
			if rgba.getpixel((left + CARD_WIDTH // 2,
					top + CARD_HEIGHT // 2))[3] != 255:
				problems.append(f"{path.name}: card {row},{column} is not "
					"opaque in the middle")
	return problems


def rounded_mask(width: int, height: int, radius: float) -> Image.Image:
	big = 4
	mask = Image.new("L", (width * big, height * big), 0)
	ImageDraw.Draw(mask).rounded_rectangle(
		(0, 0, width * big - 1, height * big - 1), radius * big, fill=255)
	return mask.resize((width, height), Image.Resampling.LANCZOS)


def build_atlas(source: pathlib.Path) -> Image.Image:
	scale = CARD_WIDTH * SUPERSAMPLE / (CARD_W - 2 * OUTLINE)
	with tempfile.TemporaryDirectory() as folder:
		rendered = pathlib.Path(folder) / "deck.png"
		subprocess.run(["rsvg-convert", "-w",
			str(round(SOURCE_WIDTH * scale)), "-o", str(rendered),
			str(source)], check=True)
		deck = Image.open(rendered).convert("RGBA")
		deck.load()

	mask = rounded_mask(CARD_WIDTH, CARD_HEIGHT, CORNER * CARD_WIDTH)
	atlas = Image.new("RGBA", (CARD_WIDTH * 13, CARD_HEIGHT * 4), (0, 0, 0, 0))
	for row in range(4):
		for column in range(13):
			left = (GRID_ORIGIN + column * PITCH_X + OUTLINE) * scale
			top = (GRID_ORIGIN + row * PITCH_Y + OUTLINE) * scale
			right = left + (CARD_W - 2 * OUTLINE) * scale
			bottom = top + (CARD_H - 2 * OUTLINE) * scale
			card = deck.resize((CARD_WIDTH, CARD_HEIGHT),
				Image.Resampling.LANCZOS, box=(left, top, right, bottom))
			# White under the corners, so no green is left at the edge,
			# then the rounded alpha.
			face = Image.new("RGBA", card.size, (255, 255, 255, 255))
			face.alpha_composite(card)
			face.putalpha(mask)
			atlas.paste(face, (column * CARD_WIDTH, row * CARD_HEIGHT))
	# The faces are flat colours: 256 of them, without dithering, keep
	# them as they are at a sixth of the size (350 KB instead of 2 MB).
	quantized = atlas.quantize(256, method=Image.Quantize.FASTOCTREE,
		dither=Image.Dither.NONE)
	# The quantizer shares a colour between the opaque face and the soft
	# edge of a corner; a face stays fully opaque (only the corners and
	# their edge are see-through).
	palette = quantized.getpalette("RGBA")
	for alpha in range(3, len(palette), 4):
		if palette[alpha] >= OPAQUE_FROM:
			palette[alpha] = 255
	quantized.putpalette(palette, "RGBA")
	return quantized


def atlas_differs(new: Image.Image, path: pathlib.Path) -> bool:
	if not path.is_file():
		return True
	old = Image.open(path).convert("RGBA")
	new = new.convert("RGBA")
	if old.size != new.size:
		return True
	difference = ImageChops.difference(old, new)
	counts = [0] * 256
	for band in difference.split():
		histogram = band.histogram()
		for value in range(256):
			counts[value] += histogram[value]
	if any(counts[25:]):
		return True
	changed = sum(counts[1:])
	return changed > new.size[0] * new.size[1] * 4 // 1000


# --- The icon ----------------------------------------------------------------

def turned(points: list, angle: float, cx: float, cy: float) -> list:
	c = math.cos(math.radians(angle))
	s = math.sin(math.radians(angle))

	def turn(x: float, y: float) -> tuple:
		dx, dy = x - cx, y - cy
		return (cx + dx * c - dy * s, cy + dx * s + dy * c)

	result = []
	for point in points:
		x, y = turn(point[0], point[1])
		ix, iy = turn(point[2], point[3])
		ox, oy = turn(point[4], point[5])
		result.append((x, y, ix, iy, ox, oy))
	return result


def heart(cx: float, cy: float, size: float) -> list:
	"""A heart of `size` wide, point down, centred on (cx, cy)."""
	s = size / 2
	top = cy - s * 0.55
	return [
		(cx, top + s * 0.25, cx - s * 0.1, top - s * 0.2,
			cx + s * 0.1, top - s * 0.2),
		(cx + s, top + s * 0.15, cx + s, top - s * 0.45,
			cx + s, top + s * 0.7),
		(cx, cy + s * 1.0, cx + s * 0.55, cy + s * 0.55,
			cx - s * 0.55, cy + s * 0.55),
		(cx - s, top + s * 0.15, cx - s, top + s * 0.7,
			cx - s, top - s * 0.45),
	]


def build_icon(icons) -> bytes:
	styles = [
		icons.solid(0x00, 0x00, 0x00, 46),                          # 0 shadow
		icons.gradient(icons.linear((14, 6), (40, 58), 1.0),
			[(0.0, (0x38, 0x98, 0xFF)), (1.0, (0x00, 0x6A, 0xD6))]), # 1 back
		icons.solid(0xFF, 0xFF, 0xFF, 170),                         # 2 edge
		icons.gradient(icons.linear((30, 8), (52, 60), 1.0),
			[(0.0, (0xFF, 0xFF, 0xFF)), (1.0, (0xE6, 0xEC, 0xF4))]), # 3 face
		icons.solid(0x0F, 0x17, 0x2A, 60),                          # 4 line
		icons.solid(0xE5, 0x48, 0x4D),                              # 5 heart
	]
	paths = []
	shapes = []

	def add(style: int, points: list, stroke: int | None = None) -> None:
		paths.append(icons.path_bytes(points, True))
		shapes.append(icons.shape(style, [len(paths) - 1], stroke=stroke))

	back = icons.rounded_rect(8, 8, 30, 46, 4)
	face = icons.rounded_rect(24, 10, 30, 46, 4)
	back = turned(back, -12, 23, 31)
	face = turned(face, 9, 39, 33)
	add(0, [(x + 1.2, y + 1.6, ix + 1.2, iy + 1.6, ox + 1.2, oy + 1.6)
		for x, y, ix, iy, ox, oy in back])
	add(1, back)
	inner = turned(icons.rounded_rect(11, 11, 24, 40, 2.4), -12, 23, 31)
	paths.append(icons.path_bytes(inner, True))
	shapes.append(icons.shape(2, [len(paths) - 1], stroke=1))
	add(0, [(x + 1.2, y + 1.6, ix + 1.2, iy + 1.6, ox + 1.2, oy + 1.6)
		for x, y, ix, iy, ox, oy in face])
	add(3, face)
	paths.append(icons.path_bytes(face, True))
	shapes.append(icons.shape(4, [len(paths) - 1], stroke=1))
	add(5, turned(heart(39, 33, 15), 9, 39, 33))
	return icons.hvif(styles, paths, shapes)


def rdef_block(icons, icon: bytes) -> str:
	return ("// The icon: an R5 card back behind a face with a heart, made by\n"
		"// scripts/generate-patience-cards.py.\n"
		"resource vector_icon {\n" + icons.hvif_hex(icon) + "\n};\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	fetch = "--fetch" in sys.argv[1:]
	icons = load_icons()

	status = 0
	icon = build_icon(icons)
	rdef = APP_RDEF.read_text(encoding="utf-8")
	new_rdef = icons.replace_block(rdef,
		r"(//[^\n]*\n)*resource vector_icon \{.*?\};\n",
		rdef_block(icons, icon))
	source = source_path(fetch, required=not check)
	if check:
		if new_rdef != rdef:
			print(f"{APP_RDEF.name}: the icon differs")
			status = 1
		problems = atlas_form_problems(ATLAS)
		for problem in problems:
			print(problem)
			status = 1
		if source is None:
			print(f"{ATLAS.name}: pixels not compared, the SVG is not in "
				f"{CACHE} (run with --fetch once)")
		elif atlas_differs(build_atlas(source), ATLAS):
			print(f"{ATLAS.name}: the card faces differ")
			status = 1
		if status == 0 and source is None:
			print("Patience: the icon is current, the card faces have the "
				"right form")
		elif status == 0:
			print("Patience: the icon and the card faces are current")
		return status
	atlas = build_atlas(source)
	APP_RDEF.write_text(new_rdef, encoding="utf-8", newline="\n")
	atlas.save(ATLAS, optimize=True)
	print(f"{APP_RDEF.name}: icon {len(icon)} bytes; {ATLAS.name}: "
		f"{ATLAS.stat().st_size} bytes")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
