#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write Sendan's program icon: an open envelope with a letter.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 18): an open envelope lying on Haiku's floor axes. Its front is a
V from the two back corners to the middle, with a thin line of
OPENING_LINE units along the opening; a letter with lines sticks out above
the V, and the flap lies open behind it as a triangle. No stamp: a stamp
belongs on the envelope's other side. The black outline goes round each
part and one shadow falls on the floor straight to the right (docs/ICONS.md,
"Perspective"). It replaces the flat tile of MAIL.md decision 25, whose
SVG (distro/artwork/sendan-icon.svg, scripts/build_sendan_svg.py) stays
for the mockups.

	python3 scripts/generate-sendan-icon.py          write the icon
	python3 scripts/generate-sendan-icon.py --check  fail when it differs

It writes the vector_icon of distro/apps/sendan/Sendan.rdef and
distro/artwork/sendan-icon.hvif.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
RDEF = ROOT / "distro" / "apps" / "sendan" / "Sendan.rdef"
HVIF = ROOT / "distro" / "artwork" / "sendan-icon.hvif"

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

FRONT = (34.0, 59.0)		# the envelope's front corner, as the sketch
W, L, T = 34.0, 20.0, 3.0	# the envelope: along u, along v, thickness
FLAP = 11.0			# how far the open flap reaches behind
NOTCH = 0.40			# the V's point, of L from the front
LETTER_OUT = 6.0		# how far the letter reaches past the back edge
OPENING_LINE = 1.2		# the line along the opening (owner)
FOLD_LINE = 0.6

PAPER = ((0xFF, 0xFF, 0xFF), (0xE6, 0xEC, 0xF4))
PAPER_LEFT = (214, 218, 226)
PAPER_RIGHT = (172, 178, 190)
FLAP_FACE = ((246, 248, 252), (0xD8, 0xE0, 0xEC))
INSIDE = ((0xD4, 0xDC, 0xE8), (0xBC, 0xC6, 0xD6))
TEXT = (168, 178, 194)
FOLD = (150, 160, 178)

SNIPPET = (
	"// SPDX-SnippetBegin\n"
	"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
	"// SPDX-License-Identifier: MIT\n"
	"// Sendan's program icon: an open envelope with a letter, in Haiku's\n"
	"// perspective (owner, 20 Dec 2026). Written by\n"
	"// scripts/generate-sendan-icon.py; do not edit the bytes by hand.\n"
)


def stroke(fl, a, b, width, h):
	"""A straight line from a to b (u, v) at height h, as a thin quad."""
	(x0, y0), (x1, y1) = fl.p(a[0], a[1], h), fl.p(b[0], b[1], h)
	length = math.hypot(x1 - x0, y1 - y0)
	nx, ny = -(y1 - y0) / length * width / 2, (x1 - x0) / length * width / 2
	return [(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)]


def build_icon() -> bytes:
	fl = floor.Floor(FRONT)
	letter_top = T + 0.6
	pocket_h = letter_top + 0.2
	parts = [(fl.cast([(u, v, T + 2) for u in (0, W) for v in (0, L + FLAP)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + FLAP + 1.5)]), floor.SHADOW)]

	# the flap, open behind the hinge
	flap = fl.face([(0, L, T), (W, L, T), (W / 2, L + FLAP, T)])
	parts.append((floor.grow(flap, floor.OUTLINE), floor.BLACK))
	parts.append((flap, floor.linear(flap, *FLAP_FACE)))
	for corner in ((0, L), (W, L)):
		parts.append((stroke(fl, corner, (W / 2, L + FLAP), 0.7, T), floor.solid(FOLD)))

	# the envelope, its inside seen over the V
	parts.append((fl.box_outline(0, W, 0, L, 0, pocket_h), floor.BLACK))
	left, right, top = fl.box(0, W, 0, L, 0, T)
	parts.append((left, floor.solid(PAPER_LEFT)))
	parts.append((right, floor.solid(PAPER_RIGHT)))
	parts.append((top, floor.linear(top, *INSIDE)))

	# the letter, standing in the pocket and out over the V
	l0, l1 = L * 0.25, L + LETTER_OUT
	parts.append((fl.box_outline(3, W - 3, l0, l1, T, letter_top), floor.BLACK))
	left, right, top = fl.box(3, W - 3, l0, l1, T, letter_top)
	parts.append((left, floor.solid(PAPER_LEFT)))
	parts.append((right, floor.solid(PAPER_RIGHT)))
	parts.append((top, floor.linear(top, *PAPER)))
	for k in range(3):
		v = l1 - 3 - k * 2.8
		u1 = W - 8 - (k % 2) * 6
		parts.append((fl.face([(7, v, letter_top), (u1, v, letter_top),
			(u1, v + 1.1, letter_top), (7, v + 1.1, letter_top)]), floor.solid(TEXT)))

	# the pocket's front: the envelope's face with a V cut from the back corners
	tip = (W / 2, L * NOTCH)
	pocket = fl.face([(u, v, pocket_h) for u, v in ((0, 0), (W, 0), (W, L), tip, (0, L))])
	parts.append((pocket, floor.linear(pocket, *PAPER)))
	for corner in ((0, 0), (W, 0)):
		parts.append((stroke(fl, corner, tip, FOLD_LINE, pocket_h), floor.solid(FOLD)))
	for corner in ((0, L), (W, L)):
		parts.append((stroke(fl, corner, tip, OPENING_LINE, pocket_h), floor.BLACK))
	return floor.icon(parts)


def rdef_with(text: str, data: bytes) -> str:
	block = SNIPPET + "resource vector_icon {\n" + floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n"
	return floor.replace_icon(text, block, RDEF.name)


def main() -> int:
	check = "--check" in sys.argv[1:]
	data = build_icon()
	text = RDEF.read_text(encoding="utf-8")
	wanted = rdef_with(text, data)
	if check:
		ok = text == wanted and HVIF.exists() and HVIF.read_bytes() == data
		if not ok:
			print(f"{RDEF.name}: the icon differs; run scripts/generate-sendan-icon.py")
			return 1
		print(f"{RDEF.name}: the icon is current ({len(data)} bytes)")
		return 0
	RDEF.write_text(wanted, encoding="utf-8", newline="\n")
	HVIF.write_bytes(data)
	print(f"{RDEF.name}: {len(data)} bytes")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
