#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write Writan's program icon: a writing pad with a fountain pen.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 10, "C2 with the pen at 75 %"): a thick pad of white sheets lying
on Haiku's floor axes, text lines along the right axis, a blue fountain
pen with a gold nib and cap raised from the pad at 45 degrees on the
screen, the Haiku black outline round the pad and round the pen, and one
flat shadow on the floor straight to the right. It replaces the tile of
4 Dec 2026. No pebble colours, so it is MIT like the rest of Writan.

Everything is plain HVIF: flat and linear-gradient styles, straight-line
paths, one path per shape. The outline is a black copy of the pad and of
the pen, pushed out by OUTLINE units and drawn under each. The geometry,
the shadow and the helpers (grow, hull, style and path bytes) follow
scripts/generate-settings-icon.py.

	python3 scripts/generate-writan-icon.py          write the icon
	python3 scripts/generate-writan-icon.py --check  fail when it differs

It writes distro/artwork/writan-icon.hvif and the vector_icon of
distro/apps/writan/Writan.rdef.
"""
from __future__ import annotations

import argparse
import importlib.util
import math
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
RDEF = ROOT / "distro" / "apps" / "writan" / "Writan.rdef"
HVIF = ROOT / "distro" / "artwork" / "writan-icon.hvif"

_spec = importlib.util.spec_from_file_location(
	"settings_icon", ROOT / "scripts" / "generate-settings-icon.py")
_gear = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_gear)
hull = _gear.hull
style_bytes = _gear.style_bytes
path_bytes = _gear.path_bytes
quoted = _gear.quoted

# The floor axes of the Haiku Icon Guidelines, from the pad's front corner:
# U runs up the left floor edge (two left per one up), V up the right one
# (one right per one up), and a height h is h straight up.
U = (-2 / math.sqrt(5), -1 / math.sqrt(5))
V = (1 / math.sqrt(2), -1 / math.sqrt(2))
# The pad's front corner on the floor. The sketch's line lay half inside
# the parts; here it lies outside, so the corner is one unit higher than
# the sketch's (32, 62) to keep the outline off the bottom edge.
FRONT = (32.0, 61.0)

PAD = 31.0					# the pad's two sides
PAD_HEIGHT = 6.0
SHEETS = 5					# lines on the pad's sides
TEXT = (8, 13, 18, 23)				# text lines, along U
TEXT_WIDTH = 1.6
TEXT_MARGIN = 5.0
TEXT_SHORT = 6.0				# every other line is shorter

# The pen: a line in space from its nib on the pad to its cap end. It rises
# PEN_DH and runs PEN_DV along V; leaning PEN_DU toward the viewer puts it
# at 45 degrees on the screen, as StyledEdit's pencil, since -U adds
# (2, 1) / sqrt 5 per unit: x = -y needs PEN_DH = 3 / sqrt 5 * PEN_DU.
PEN_LENGTH = 0.75				# the owner's choice of four lengths
PEN_DV = 36.0 * PEN_LENGTH
PEN_DH = 8.0 * PEN_LENGTH
PEN_DU = PEN_DH * math.sqrt(5) / 3
NIB_AT = (13.0, 11.0, PAD_HEIGHT)
PEN_WIDTH = 6.0
NIB_LENGTH = 8.0
CAP_LENGTH = 6.0
SLIT_LENGTH = 5.0
SLIT_WIDTH = 0.8

OUTLINE = 2.0					# black band outside every part, units
SHADOW_ALPHA = 104				# as the Settings gear
SHADOW_REACH = 0.3				# right shift per unit of height
SHADOW_RISE = 0.14				# the floor's perspective

PAPER = (255, 255, 255)
PAPER_LEFT = (214, 218, 226)			# the side facing left, half lit
PAPER_RIGHT = (172, 178, 190)			# the side facing right, away
SHEET_LEFT = PAPER_RIGHT
SHEET_RIGHT = (140, 146, 158)
LINE = (168, 178, 194)
BLUE = ((206, 228, 255), (62, 128, 214))	# top, bottom, as the gear
GOLD = ((255, 236, 170), (206, 150, 40))
SLIT = (90, 60, 10)

MARK = "// Writan's program icon: a writing pad with a fountain pen."


def p(u: float, v: float, h: float = 0.0) -> tuple[float, float]:
	return (FRONT[0] + u * U[0] + v * V[0], FRONT[1] + u * U[1] + v * V[1] - h)


def face(points) -> list[tuple[float, float]]:
	return [p(*q) for q in points]


def linear(points, c0, c1):
	ys = [y for _, y in points]
	return ("linear", min(ys), max(ys), c0, c1)


def solid(colour, alpha=255):
	return ("solid", colour + (alpha,))


def cast(points) -> list[tuple[float, float]]:
	"""Points (u, v, h) cast on the floor, straight to the right, with the
	floor points under them: the hull is the shadow."""
	out = []
	for u, v, h in points:
		x, y = p(u, v)
		out.append((x + h * SHADOW_REACH, y - h * SHADOW_RISE))
		out.append((x, y))
	return hull(out)


def pen_points():
	nib = p(*NIB_AT)
	end = p(NIB_AT[0] - PEN_DU, NIB_AT[1] + PEN_DV, NIB_AT[2] + PEN_DH)
	length = math.hypot(end[0] - nib[0], end[1] - nib[1])
	ax, ay = (end[0] - nib[0]) / length, (end[1] - nib[1]) / length
	nx, ny = -ay, ax
	w = PEN_WIDTH / 2

	def at(d, side):
		return (nib[0] + ax * d + nx * w * side, nib[1] + ay * d + ny * w * side)

	return nib, (ax, ay), length, at


def geometry():
	"""The parts in drawing order: (kind, polygon, fill)."""
	parts = []
	S, H = PAD, PAD_HEIGHT

	# The shadows, under everything: the pen's (only its end shows beside
	# the pad) and the pad's.
	end = (NIB_AT[0] - PEN_DU, NIB_AT[1] + PEN_DV, NIB_AT[2] + PEN_DH)
	parts.append(("shadow", cast([(u0 + du, v, h) for u0, v, h in (NIB_AT, end)
		for du in (-2.5, 2.5)]), solid((0, 0, 0), SHADOW_ALPHA)))
	parts.append(("shadow", cast([(u, v, H) for u in (0, S) for v in (0, S)]
		+ [(u, v, 0) for u in (-1.5, S) for v in (-1.5, S + 1.5)]),
		solid((0, 0, 0), SHADOW_ALPHA)))

	# The pad: its outline, then the side facing left (v = 0), the side
	# facing right (u = 0) and the top.
	corners = [p(u, v, h) for u in (0, S) for v in (0, S) for h in (0, H)]
	parts.append(("outline", _gear.grow(hull(corners), OUTLINE), solid((0, 0, 0))))
	parts.append(("side", face([(0, 0, 0), (S, 0, 0), (S, 0, H), (0, 0, H)]),
		solid(PAPER_LEFT)))
	parts.append(("side", face([(0, 0, 0), (0, S, 0), (0, S, H), (0, 0, H)]),
		solid(PAPER_RIGHT)))
	parts.append(("top", face([(0, 0, H), (S, 0, H), (S, S, H), (0, S, H)]),
		solid(PAPER)))
	for k in range(1, SHEETS + 1):
		parts.append(("sheet", face([(0, 0, k), (S, 0, k), (S, 0, k + 0.35),
			(0, 0, k + 0.35)]), solid(SHEET_LEFT)))
		parts.append(("sheet", face([(0, 0, k), (0, S, k), (0, S, k + 0.35),
			(0, 0, k + 0.35)]), solid(SHEET_RIGHT)))
	for i, u in enumerate(TEXT):
		v_end = S - TEXT_MARGIN - (TEXT_SHORT if i % 2 else 0)
		parts.append(("text", face([(u, TEXT_MARGIN, H), (u, v_end, H),
			(u + TEXT_WIDTH, v_end, H), (u + TEXT_WIDTH, TEXT_MARGIN, H)]), solid(LINE)))

	# The pen: its outline over the pad, the body, the cap, the nib and the
	# nib's slit.
	nib, (ax, ay), length, at = pen_points()
	outline = [nib, at(NIB_LENGTH, 1), at(length, 1), at(length, -1), at(NIB_LENGTH, -1)]
	parts.append(("outline", _gear.grow(outline, OUTLINE), solid((0, 0, 0))))
	body = [at(NIB_LENGTH, 1), at(length, 1), at(length, -1), at(NIB_LENGTH, -1)]
	top = min(y for _, y in body)
	bottom = max(y for _, y in body)
	parts.append(("body", body, ("linear", top, bottom, BLUE[0], BLUE[1])))
	cap = [at(length - CAP_LENGTH, 1), at(length, 1), at(length, -1),
		at(length - CAP_LENGTH, -1)]
	parts.append(("cap", cap, ("linear", top, bottom, GOLD[0], GOLD[1])))
	tip = [nib, at(NIB_LENGTH, 1), at(NIB_LENGTH, -1)]
	parts.append(("nib", tip, linear([(0, nib[1] - 3), (0, at(NIB_LENGTH, 0)[1] + 3)],
		GOLD[0], GOLD[1])))
	nx, ny = -ay, ax
	s = SLIT_WIDTH / 2
	far = (nib[0] + ax * SLIT_LENGTH, nib[1] + ay * SLIT_LENGTH)
	parts.append(("slit", [(nib[0] + nx * s, nib[1] + ny * s), (far[0] + nx * s, far[1] + ny * s),
		(far[0] - nx * s, far[1] - ny * s), (nib[0] - nx * s, nib[1] - ny * s)], solid(SLIT)))
	return parts


def icon() -> bytes:
	styles: list[bytes] = []
	paths: list[bytes] = []
	shapes: list[tuple[int, int]] = []
	for _, polygon, fill in geometry():
		style = style_bytes(fill)
		if style not in styles:
			styles.append(style)
		paths.append(path_bytes(polygon))
		shapes.append((styles.index(style), len(paths) - 1))
	if max(len(styles), len(paths), len(shapes)) > 255:
		raise SystemExit("more than 255 styles, paths or shapes")
	blob = bytearray(b"ncif")
	blob.append(len(styles))
	for style in styles:
		blob += style
	blob.append(len(paths))
	for path in paths:
		blob += path
	blob.append(len(shapes))
	for style, path in shapes:
		blob += bytes([10, style, 1, path, 0])
	return bytes(blob)


def rdef_with(text: str, data: bytes) -> str:
	block = (
		MARK + "\n"
		"// Haiku's floor axes, outline and shadow (owner, 20 Dec 2026). Written by\n"
		"// scripts/generate-writan-icon.py; do not edit the bytes by hand.\n"
		"resource vector_icon {\n" + quoted(data) + "\n};\n"
	)
	# The old icon, with its snippet lines or the comment lines above it.
	new, count = re.subn(
		r"(?:^// SPDX-SnippetBegin\n)?(?:^//[^\n]*\n)*^resource vector_icon \{.*?^\};\n"
		r"(?:^// SPDX-SnippetEnd\n)?", lambda _: block, text, count=1, flags=re.S | re.M)
	if count != 1:
		raise SystemExit(f"{RDEF.relative_to(ROOT)}: no vector_icon found")
	return new


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--check", action="store_true",
		help="fail when Writan.rdef or writan-icon.hvif do not hold this icon")
	args = parser.parse_args()
	data = icon()
	text = RDEF.read_text(encoding="utf-8")
	wanted = rdef_with(text, data)
	if args.check:
		if text != wanted or not HVIF.exists() or HVIF.read_bytes() != data:
			sys.exit("the Writan icon differs from scripts/generate-writan-icon.py; run it")
		print(f"Writan icon OK ({len(data)} bytes)")
		return
	RDEF.write_text(wanted, encoding="utf-8", newline="\n")
	HVIF.write_bytes(data)
	print(f"wrote the Writan icon, {len(data)} bytes")


if __name__ == "__main__":
	main()
