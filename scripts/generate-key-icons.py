#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of Shortcuts and Keymap: Haiku's, with the normal outline.

Haiku draws the line round Keymap's keys 3 units wide in place of 4, and in
Shortcuts the line round the two pressed keys blue. Here every key has the
black line of the other icons (owner, 22 Dec 2026,
docs/design/ICON-PERSPECTIVE.md, section 25). In Shortcuts the pressed keys
themselves are blue, without Haiku's leaf, and the icon is as large as the
others. The other shapes are Haiku's, unchanged.

	python3 scripts/generate-key-icons.py          write the icons
	python3 scripts/generate-key-icons.py --check  fail when one differs

Each icon is the vector_icon of a copy of the program's Haiku rdef under
distro/rest/src/preferences/. Settings shows both by their signature.
"""
from __future__ import annotations

import importlib.util
import pathlib
import re
import subprocess
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

HAIKU_HEADER = (
	"/*\n"
	" * SPDX-FileCopyrightText: Haiku, Inc.\n"
	" * SPDX-License-Identifier: MIT\n"
	" *\n"
	" * {where}, copied into R5; Haiku's file\n"
	" * has no header of its own. The icon in the MIT snippet below is Haiku's,\n"
	" * changed by R5.\n"
	" */\n")
SNIPPET = (
	"// SPDX-SnippetBegin\n"
	"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
	"// SPDX-SnippetCopyrightText: Haiku, Inc.\n"
	"// SPDX-License-Identifier: MIT\n"
	"// {what} (owner, 22 Dec 2026).\n"
	"// Written by scripts/{script}; do not edit the bytes by hand.\n")

LINE = 4
KEYMAP_PLACE = (0.94, 0.0, 0.0, 0.94, 0.2, 1.5)	# room for the wider line
SHORTCUTS_PLACE = (1.09, 0.0, 0.0, 1.09, -5.9, -3.4)
# Shortcuts' shapes: 0, 1 shadows; 2 to 5 the blue glow; then for each key its
# line, left, right, top and letter: Z from 6, X from 11, the leaf key from 16
Z_KEY, X_KEY, LEAF_KEY, SHORTCUTS_SHAPES = 6, 11, 16, 21
# The corners of the pressed keys, as Haiku's: low left, low front, low right,
# top left, top front, top right, top back
Z_CORNERS = ((11.88, 27.67), (26.87, 35.13), (38.12, 23.93),
	(15.63, 17.4), (26.87, 22.07), (36.25, 13.67), (25.0, 9.0))
LEAF_CORNERS = ((8.13, 45.8), (26.87, 55.13), (38.12, 43.93),
	(11.88, 35.53), (26.87, 42.07), (36.25, 33.67), (21.25, 27.14))
BLUE_LEFT = ((120, 178, 248), (52, 120, 220))
BLUE_RIGHT = ((20, 72, 160), (44, 100, 196))
BLUE_TOP = ((200, 226, 255), (150, 196, 250))


def _haiku_text(source: str) -> str:
	return subprocess.run(["git", "-C", str(ROOT), "show", "HEAD:" + source], check=True,
		capture_output=True).stdout.decode("utf-8").replace("\r\n", "\n")


def haiku_icon(source: str) -> bytes:
	text = _haiku_text(source)
	block = text[text.index("resource vector_icon"):]
	return bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]+)"', block[:block.index("};")])))


def keymap_icon(haiku: bytes) -> bytes:
	return floor.icon((), [(floor.restroked(haiku, {0: LINE, 4: LINE, 9: LINE}), KEYMAP_PLACE)])


def _pressed(corners) -> bytes:
	"""The three sides of a blue key."""
	low_left, low_front, low_right, left, front, right, back = corners
	sides = (([low_left, left, front, low_front], BLUE_LEFT),
		([low_front, front, right, low_right], BLUE_RIGHT),
		([left, front, right, back], BLUE_TOP))
	return floor.icon([(points, floor.linear(points, *colours)) for points, colours in sides])


def shortcuts_icon(haiku: bytes) -> bytes:
	def kept(*shapes):
		return floor.restroked(haiku, {},
			[i for i in range(SHORTCUTS_SHAPES) if i not in shapes])

	# The line of a blue key is Haiku's own path, in black
	layers = (kept(0, 1), _black_line(kept(Z_KEY)), _pressed(Z_CORNERS), kept(Z_KEY + 4),
		kept(*range(X_KEY, X_KEY + 5)), _black_line(kept(LEAF_KEY)), _pressed(LEAF_CORNERS))
	return floor.icon((), [(layer, SHORTCUTS_PLACE) for layer in layers])


def _black_line(line: bytes) -> bytes:
	"""Haiku's blue line in black: its style is the only opaque blue one."""
	blue = bytes([3, 0, 62, 191])	# HVIF: a solid colour without alpha
	if line.count(blue) != 1:
		raise SystemExit("Shortcuts: the blue line is not as expected")
	return line.replace(blue, bytes([3, 0, 0, 0]))


ICONS = (
	("haiku/src/preferences/keymap/Keymap.rdef", keymap_icon,
		"Haiku's Keymap icon with the normal outline"),
	("haiku/src/preferences/shortcuts/Shortcuts.rdef", shortcuts_icon,
		"Haiku's Shortcuts icon with a black outline and blue pressed keys"),
)


def wanted_text(copy: pathlib.Path, haiku: str, data: bytes, what: str,
		script: str = "generate-key-icons.py") -> str:
	if copy.is_file():
		text = copy.read_text(encoding="utf-8")
	else:
		text = HAIKU_HEADER.format(where=haiku) + _haiku_text(haiku)
	block = (SNIPPET.format(what=what, script=script) + "resource vector_icon {\n" + floor.quoted(data)
		+ "\n};\n// SPDX-SnippetEnd\n")
	text = floor.replace_icon(text, block, copy.name)
	return "\n".join(line.rstrip() for line in text.rstrip("\n").split("\n")) + "\n"


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for haiku, make, what in ICONS:
		copy = ROOT / haiku.replace("haiku/src/", "distro/rest/src/", 1)
		data = make(haiku_icon(haiku))
		text = wanted_text(copy, haiku, data, what)
		if check:
			live = copy.read_text(encoding="utf-8") if copy.is_file() else ""
			print(f"{copy.name}: " + ("current" if live == text
				else "differs; run scripts/generate-key-icons.py"))
			status |= live != text
			continue
		copy.parent.mkdir(parents=True, exist_ok=True)
		copy.write_text(text, encoding="utf-8", newline="\n")
		print(f"{copy.name}: {len(data)} bytes")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
