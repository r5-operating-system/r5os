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

It also writes the vector_icon of distro/apps/patience/Patience.rdef: a
deck of R5 blue backs with the ace of hearts on it, on Haiku's floor axes
(owner, 20 Dec 2026). R5's own drawing, MIT. --icon writes only the icon,
without the SVG.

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
# Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
# section 12, "P2b with the ace's shadow"): a deck of R5 blue backs lying on
# Haiku's floor axes, the ace of hearts lying on it a little turned, each
# with the black line, the ace's shadow on the deck and the deck's on the
# floor. Written with scripts/floor_icon.py.

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

FRONT = (32.0, 60.0)		# the deck's front corner; the sketch's (33, 62)
				# moved up and left one, as the line now lies outside
DECK_W, DECK_L, DECK_H = 27.0, 38.0, 7.0
ACE_AT = (12.0, 16.0)		# the ace's middle on the deck, (u, v)
ACE_TURN = 0.28			# radians, in the floor's plane
ACE_THICK = 0.9
CARD_LIFT = 3.0			# the ace's shadow is cast as from this height: a
				# true 0.9 would hide it
BACK_INSET = 3.0		# the white line on the back
BACK_LINE = 0.7
HEART_SIZE = 13.0 * DECK_W / 22.0
CORNER_HEART = 4.2

BACK = ((0x38, 0x98, 0xFF), (0x00, 0x6A, 0xD6))
FACE = ((0xFF, 0xFF, 0xFF), (0xE6, 0xEC, 0xF4))
SIDE_LEFT = (214, 220, 230)
SIDE_RIGHT = (170, 178, 192)
PAGE_LEFT = (170, 178, 192)
PAGE_RIGHT = (140, 146, 158)
HEART = (0xE5, 0x48, 0x4D)


def rect_uv(cu, cv, w, l, turn):
	c, s = math.cos(turn), math.sin(turn)
	return [(cu + du * c - dv * s, cv + du * s + dv * c)
		for du, dv in ((-w / 2, -l / 2), (w / 2, -l / 2), (w / 2, l / 2), (-w / 2, l / 2))]


def heart_uv(cu, cv, size, turn):
	"""A heart in the floor's plane, its point toward -v."""
	points = []
	c, s = math.cos(turn), math.sin(turn)
	for i in range(40):
		t = 2 * math.pi * i / 40
		x = 16 * math.sin(t) ** 3 / 34 * size
		y = (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t)
			- math.cos(4 * t)) / 34 * size
		points.append((cu + x * c - y * s, cv + x * s + y * c))
	return points


def strip(fl, a, b, width, h):
	"""A line of `width` units from a to b, (u, v), lying at height h."""
	du, dv = b[0] - a[0], b[1] - a[1]
	n = math.hypot(du, dv)
	ou, ov = -dv / n * width / 2, du / n * width / 2
	return [fl.p(a[0] + ou, a[1] + ov, h), fl.p(b[0] + ou, b[1] + ov, h),
		fl.p(b[0] - ou, b[1] - ov, h), fl.p(a[0] - ou, a[1] - ov, h)]


def build_icon() -> bytes:
	fl = floor.Floor(FRONT)
	W, L, D = DECK_W, DECK_L, DECK_H
	ace = rect_uv(ACE_AT[0], ACE_AT[1], W, L, ACE_TURN)
	parts = []
	parts.append((fl.cast([(u, v, D + 1) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + 1.5)]
		+ [(u, v, D + CARD_LIFT) for u, v in ace]), floor.SHADOW))
	# the deck
	parts.append((fl.box_outline(0, W, 0, L, 0, D), floor.BLACK))
	left, right, top = fl.box(0, W, 0, L, 0, D)
	parts.append((left, floor.solid(SIDE_LEFT)))
	parts.append((right, floor.solid(SIDE_RIGHT)))
	parts.append((top, floor.linear(top, BACK[0], BACK[1])))
	for k in range(1, int(D)):
		parts.append((fl.face([(0, 0, k), (W, 0, k), (W, 0, k + 0.3), (0, 0, k + 0.3)]),
			floor.solid(PAGE_LEFT)))
		parts.append((fl.face([(0, 0, k), (0, L, k), (0, L, k + 0.3), (0, 0, k + 0.3)]),
			floor.solid(PAGE_RIGHT)))
	i = BACK_INSET
	frame = [(i, i), (W - i, i), (W - i, L - i), (i, L - i)]
	for n in range(4):
		parts.append((strip(fl, frame[n], frame[(n + 1) % 4], BACK_LINE, D),
			floor.solid((255, 255, 255), 170)))
	# the ace's shadow on the deck
	parts.append((floor.clip(fl.cast_on(ace, D, CARD_LIFT), top), floor.SHADOW))
	# the ace
	ace_top = [fl.p(u, v, D + ACE_THICK) for u, v in ace]
	ace_all = floor.hull(ace_top + [fl.p(u, v, D) for u, v in ace])
	parts.append((floor.grow(ace_all, floor.OUTLINE), floor.BLACK))
	parts.append((ace_all, floor.solid(SIDE_RIGHT)))
	parts.append((ace_top, floor.linear(ace_top, FACE[0], FACE[1])))
	h = D + ACE_THICK
	parts.append(([fl.p(u, v, h) for u, v in heart_uv(*ACE_AT, HEART_SIZE, ACE_TURN)],
		floor.solid(HEART)))
	(u0, v0), _, (u2, v2), _ = ace
	cu, cv = u2 + (u0 - u2) * 0.16, v2 + (v0 - v2) * 0.12
	parts.append(([fl.p(u, v, h) for u, v in heart_uv(cu, cv, CORNER_HEART, ACE_TURN)],
		floor.solid(HEART)))
	return floor.icon(parts)


def rdef_block(icon: bytes) -> str:
	return ("// The icon: a deck of R5 blue backs with the ace of hearts on it, on\n"
		"// Haiku's floor axes (owner, 20 Dec 2026). Written by\n"
		"// scripts/generate-patience-cards.py; do not edit the bytes by hand.\n"
		"resource vector_icon {\n" + floor.quoted(icon) + "\n};\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	fetch = "--fetch" in sys.argv[1:]
	only_icon = "--icon" in sys.argv[1:]

	status = 0
	icon = build_icon()
	rdef = APP_RDEF.read_text(encoding="utf-8")
	new_rdef = floor.replace_icon(rdef, rdef_block(icon), APP_RDEF.name)
	if only_icon and not check:
		APP_RDEF.write_text(new_rdef, encoding="utf-8", newline="\n")
		print(f"{APP_RDEF.name}: icon {len(icon)} bytes")
		return 0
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
