#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icon of Sounds: a wooden speaker with two sound waves.

It takes the place of Haiku's hand bell (owner, 23 Dec 2026,
docs/design/ICON-PERSPECTIVE.md, section 29: G5 with H1). The Sound page of Settings
shows it by the program's signature. It is drawn on Haiku's floor axes with
scripts/floor_icon.py.

	python3 scripts/generate-sounds-icon.py          write the icon
	python3 scripts/generate-sounds-icon.py --check  fail when it differs

The icon is the vector_icon of a copy of Haiku's Sounds.rdef under
distro/rest/src/.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
HAIKU = "haiku/src/preferences/sounds/Sounds.rdef"
COPY = ROOT / "distro/rest/src/preferences/sounds/Sounds.rdef"

_spec = importlib.util.spec_from_file_location("modern_icons", SCRIPTS / "generate-modern-icons.py")
modern = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(modern)
floor = modern.floor
solid, linear, BLACK = floor.solid, floor.linear, floor.BLACK

BOX = (0, 25, 0, 20, 0, 42)
# The whole icon is made smaller at the end, and its black line with it. This
# width gives a line R5 draws dark at 32 pixels.
SCALE, LINE = 0.85, 2.6
WOOD, WOOD_L, WOOD_R = ((240, 186, 120), (206, 142, 76)), (196, 130, 66), (138, 84, 36)
# The middle and the size of each cone on the front; its rings from the
# outside in, as a part of that size
CONES = ((12.5, 14, 10), (12.5, 33, 5.6))
EDGE = (18, 20, 25)
RINGS = ((0.84, (70, 78, 92), (120, 130, 148)), (0.56, (34, 38, 47), (70, 78, 92)),
	(0.3, (150, 206, 255), (40, 128, 226)))
# The sound waves, to the left: the radius round the front's middle and half
# the angle of each; clear of the box and of each other
WAVES, WAVE_WIDTH, WAVE_LINE, WAVE = ((22.3, 25), (31.2, 29)), 2.8, 2.3, (80, 170, 255)

SNIPPET = """// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A wooden speaker, in place of the hand bell (owner, 23 Dec 2026).
// Written by scripts/generate-sounds-icon.py; do not edit the bytes by hand.
"""


def sounds() -> bytes:
	fl = floor.Floor((42.0, 58.0))

	def on_front(u, h, r, degrees):
		return [fl.p(u + r * math.cos(math.radians(a)), 0, h + r * math.sin(math.radians(a)))
			for a in degrees]

	parts = [(fl.cast(modern.corners(BOX)), floor.SHADOW)]
	parts += modern.lined_box(fl, BOX, WOOD, WOOD_L, WOOD_R, LINE)
	for u, h, r in CONES:
		parts.append((on_front(u, h, r, range(0, 360, 9)), solid(EDGE)))
		for size, top, bottom in RINGS:
			ring = on_front(u, h, r * size, range(0, 360, 9))
			parts.append((ring, linear(ring, top, bottom)))
	x, y = fl.p(BOX[1] / 2, 0, BOX[5] / 2)
	for r, half in WAVES:
		line = [(x - r * math.cos(math.radians(a)), y + r * math.sin(math.radians(a)))
			for a in range(-half, half + 1, 5)]
		parts += [(modern._tube(line, WAVE_WIDTH + 2 * WAVE_LINE), BLACK),
			(modern._tube(line, WAVE_WIDTH), solid(WAVE))]
	return floor.icon((), [(floor.icon(parts), floor.scaled(SCALE, 5.2, 11.0))])


def wanted_text() -> str:
	if COPY.is_file():
		text = COPY.read_text(encoding="utf-8")
	else:
		text = (modern.screen.HAIKU_HEADER.format(where=HAIKU) + "\n"
			+ modern.info.haiku_text(HAIKU).strip("\n") + "\n")
	return floor.replace_icon(text, SNIPPET + "resource vector_icon {\n" + floor.quoted(sounds())
		+ "\n};\n// SPDX-SnippetEnd\n", COPY.name)


def main() -> int:
	text = wanted_text()
	if "--check" in sys.argv[1:]:
		current = COPY.is_file() and COPY.read_text(encoding="utf-8") == text
		print(f"{COPY.name}: " + ("current" if current
			else "differs; run scripts/generate-sounds-icon.py"))
		return 0 if current else 1
	COPY.parent.mkdir(parents=True, exist_ok=True)
	COPY.write_text(text, encoding="utf-8", newline="\n")
	print(f"{COPY.name}: written")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
