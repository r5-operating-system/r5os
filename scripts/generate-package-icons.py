#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the icons of software packages (docs/ICONS.md, "Software
packages"; docs/design/ICON-PERSPECTIVE.md, section 31; owner, 23 Dec 2026).

A package is a narrow cardboard box standing on Haiku's floor axes, closed
with tape. An .hpkg has the three blocks of Haiku's application icon in front
of it.

Writes the META:ICON of two files in distro/mime_db. A file that is not there
yet starts as Haiku's, read from git.

    python scripts/generate-package-icons.py           write the files
    python scripts/generate-package-icons.py --check   compare, status 1 if one differs
"""
from __future__ import annotations

import importlib.util
import pathlib
import re
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
MIME_DB = ROOT / "distro/mime_db"
HAIKU_MIME_DB = "haiku/src/data/mime_db/"


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


modern = _load("modern_icons", "generate-modern-icons.py")
info, floor = modern.info, modern.floor

SOFTWARE = "application/x-scode-upkg"
PACKAGE = "application/x-vnd.haiku-package"
PROGRAM = "application/x-vnd.be-elfexecutable"
PROGRAM_SHAPES = 18	# Haiku's three blocks; the first shape is their shadow
# Their black lines, wider because the blocks are made smaller
BLOCK_LINES = {0: 6, 1: 8, 6: 6, 12: 6, 13: 8}
BLOCKS_PLACE = floor.scaled(0.48, 3.0, 30.6)

FRONT = (42.0, 60.0)		# the front corner on the floor
W, L, H, LINE = 38, 11, 38, 2.4
BOX_PLACE = floor.scaled(0.912, 1.53, 5.90)	# as large as the 64 grid allows
WHITE, SHADE = (255, 255, 255), (0, 0, 0)
CARDBOARD = (200, 146, 92)
TAPE = ((246, 230, 200), (236, 212, 170))	# on the top, on the front


def _mix(colour, other, part):
	return tuple(round(a + (b - a) * part) for a, b in zip(colour, other))


def _at(corners, x: float, y: float) -> tuple:
	"""A point on a face; x and y run from 0 to 1, from the upper left."""
	return tuple((1 - y) * ((1 - x) * a + x * b) + y * ((1 - x) * d + x * c)
		for a, b, c, d in zip(*corners))


def _strip(corners, x0, x1, y1):
	"""The part of a face from its top down to y1, between x0 and x1."""
	return [_at(corners, x0, 0), _at(corners, x1, 0), _at(corners, x1, y1), _at(corners, x0, y1)]


def box_icon() -> bytes:
	fl = floor.Floor(FRONT)
	box = (0, W, 0, L, 0, H)
	corners = modern.corners(box)
	left, right, top = fl.box(*box)
	front = fl.face([(W, 0, H), (0, 0, H), (0, 0, 0), (W, 0, 0)])
	lid = fl.face([(W, L, H), (0, L, H), (0, 0, H), (W, 0, H)])
	parts = [(fl.cast(corners), floor.SHADOW),
		(floor.grow(floor.hull([fl.p(*c) for c in corners]), LINE), floor.BLACK),
		(left, floor.linear(left, _mix(CARDBOARD, WHITE, 0.3), CARDBOARD)),
		(right, floor.linear(right, _mix(CARDBOARD, SHADE, 0.25), _mix(CARDBOARD, SHADE, 0.5))),
		(top, floor.linear(top, _mix(CARDBOARD, WHITE, 0.3), _mix(CARDBOARD, WHITE, 0.08))),
		(_strip(lid, 0.4, 0.6, 1), floor.solid(TAPE[0])),
		(_strip(front, 0.4, 0.6, 0.24), floor.solid(TAPE[1]))]
	return floor.icon((), [(floor.icon(parts), BOX_PLACE)])


def package_icon() -> bytes:
	program = _icon_bytes(info.haiku_text(HAIKU_MIME_DB + PROGRAM))
	blocks = floor.restroked(floor.subset(program, range(1, PROGRAM_SHAPES), PROGRAM_SHAPES),
		BLOCK_LINES)
	return floor.icon((), [(box_icon(), floor.IDENTITY), (blocks, BLOCKS_PLACE)])


def _icon_bytes(text: str) -> bytes:
	block = text[text.index('"META:ICON"'):]
	return bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]+)"', block[:block.index("};")])))


def wanted_text(mime: str, data: bytes, what: str, haiku_shapes: bool, script: str) -> str:
	"""The type file `mime` with `data` as its icon. `what` describes the icon;
	`haiku_shapes` when shapes of Haiku's are in it."""
	path = MIME_DB / mime
	if path.is_file():
		text = path.read_text(encoding="utf-8")
	else:
		text = ("// SPDX-FileCopyrightText: Haiku, Inc.\n// SPDX-License-Identifier: MIT\n//\n"
			f"// Haiku's {mime}; the icon is R5's, in the MIT snippet.\n\n"
			+ info.haiku_text(HAIKU_MIME_DB + mime).lstrip("\n"))
	holders = "// SPDX-SnippetCopyrightText: Haiku, Inc.\n" if haiku_shapes else ""

	def block(found):
		return ("// SPDX-SnippetBegin\n"
			f"// SPDX-SnippetCopyrightText: {info.R5}\n" + holders
			+ "// SPDX-License-Identifier: MIT\n"
			f"// {what} (owner, 23 Dec 2026).\n"
			f"// Written by scripts/{script}; do not edit the bytes by hand.\n"
			f"resource({found.group(1)}, \"META:ICON\") #'VICN' array {{\n"
			+ floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n")

	text = text.rstrip("\n") + "\n"
	new, count = re.subn(r"(?:^// SPDX-SnippetBegin\n(?:^//[^\n]*\n)+)?"
		r"^resource\((\d+), \"META:ICON\"\) #'VICN' array \{\n.*?^\};\n"
		r"(?:^// SPDX-SnippetEnd\n)?", block, text, count=1, flags=re.S | re.M)
	if count != 1:
		raise SystemExit(f"{mime}: no META:ICON")
	return "\n".join(line.rstrip() for line in new.split("\n"))


def write_types(icons, script: str) -> int:
	"""Write, or with --check compare, the type files of `icons`: a MIME type,
	its icon, what the icon is and whether shapes of Haiku's are in it."""
	check = "--check" in sys.argv[1:]
	status = 0
	for mime, data, what, haiku_shapes in icons:
		path = MIME_DB / mime
		text = wanted_text(mime, data, what, haiku_shapes, script)
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{mime}: " + ("current" if live == text else f"differs; run scripts/{script}"))
			status |= live != text
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{mime}: written")
	return status


def main() -> int:
	return write_types((
		(SOFTWARE, box_icon(), "R5's box", False),
		(PACKAGE, package_icon(), "R5's box with Haiku's blocks", True),
	), "generate-package-icons.py")


if __name__ == "__main__":
	raise SystemExit(main())
