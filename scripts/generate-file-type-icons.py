#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the icons of fonts, e-books, old Office files and Recovery
(docs/ICONS.md, "Fonts, e-books, old Office files and Recovery";
docs/design/ICON-PERSPECTIVE.md, section 35; owner, 29 Dec 2026).

A font is Haiku's empty sheet with the blue A of Haiku's FontDemo, and a label
with the format. An e-book is a thick blue book with a red ribbon. A DOC, XLS
or PPT file has the sheet of the newer format with R5's label. Recovery is
Haiku's drive with a green arrow back.

Writes the META:ICON of the files in distro/mime_db, which must be there, and
the vector_icon of Recovery.rdef.

    python scripts/generate-file-type-icons.py           write the files
    python scripts/generate-file-type-icons.py --check   compare, status 1 if one differs
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import re
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


packages = _load("package_icons", "generate-package-icons.py")
documents = _load("document_icons", "generate-writan-icons.py")
computer = _load("computer_icons", "generate-computer-icons.py")
modern, info, floor = packages.modern, packages.info, packages.floor
_mix, WHITE, BLACK = packages._mix, packages.WHITE, packages.SHADE
solid, linear = floor.solid, floor.linear

RECOVERY = packages.ROOT / "distro/rest/src/apps/recovery/Recovery.rdef"
FONT_DEMO = "haiku/src/apps/fontdemo/FontDemo.rdef"
OPEN_XML = "application/vnd.openxmlformats-officedocument."

BLUE, GREEN, ORANGE, PURPLE = (43, 108, 214), (24, 132, 62), (226, 112, 20), (150, 62, 170)


def haiku_type_icon(mime: str) -> bytes:
	return packages._icon_bytes(info.haiku_text(packages.HAIKU_MIME_DB + mime))


# --- Fonts ------------------------------------------------------------------------

LETTER_LINE = {1: 7}		# the line of Haiku's A, wider because it is made smaller
LETTER_PLACE = floor.scaled(0.56, 12, 0)
FONT_PLACE = floor.scaled(0.9769, 0.0966, 0.8458)


def font(label: str) -> bytes:
	sheet = documents.labelled(haiku_type_icon("application.super"), 0, PURPLE, label)
	letter = floor.restroked(info.icon_bytes(info.haiku_text(FONT_DEMO)), LETTER_LINE)
	return floor.icon((), [(floor.icon((), [(sheet, floor.IDENTITY),
		(letter, LETTER_PLACE)]), FONT_PLACE)])


# --- E-books ----------------------------------------------------------------------

COVER, GOLD, PALE, RIBBON = (38, 110, 215), (255, 215, 80), (190, 215, 255), (225, 45, 50)
# the pages and the lines on them, on the left and on the right side
PAGES = (((248, 246, 236), (196, 192, 178)), ((222, 218, 204), (176, 172, 158)))
BOOK_PLACE = floor.scaled(1.0174, -1.9432, -2.7312)


def book() -> bytes:
	fl = floor.Floor((37, 61))
	W, L, H, BOARD = 36, 32, 15, 2.8
	box = (0, W, 0, L, 0, H)
	parts = [computer._shadow(fl, *box)] + computer._box(fl, box, COVER)
	low, high = BOARD, H - BOARD

	def left(h0, h1):
		return fl.face([(W - 3, 0, h1), (0, 0, h1), (0, 0, h0), (W - 3, 0, h0)])

	def right(h0, h1):
		return fl.face([(0, 0, h1), (0, L - 3, h1), (0, L - 3, h0), (0, 0, h0)])

	for side, (paper, line) in zip((left, right), PAGES):
		parts.append((side(low, high), solid(paper)))
		parts += [(side(h, h + 0.9), solid(line)) for h in (5.2, 7.6, 10)]
	for (u0, u1, v0, v1), colour in (((9, 27, 20, 26), GOLD), ((12, 24, 13, 16), PALE)):
		parts.append((fl.face([(u1, v0, H), (u0, v0, H), (u0, v1, H), (u1, v1, H)]),
			solid(colour)))
	ribbon = fl.face([(8, 0, high), (13, 0, high), (13, -5, 0), (10.5, -3, 1.5), (8, -5, 0)])
	parts += [(ribbon, floor.BLACK, 3), (ribbon, solid(RIBBON))]
	return floor.icon((), [(floor.icon(parts), BOOK_PLACE)])


# --- Old Office files -------------------------------------------------------------

def office(newer: str, flag: int, colour, label: str) -> bytes:
	"""The sheet of `newer` without its flag, the last `flag` shapes."""
	return documents.labelled(haiku_type_icon(newer), flag, colour, label)


# --- Recovery ---------------------------------------------------------------------

ARROW = ((150, 235, 130), (40, 160, 58))
ARROW_LINE, ARROW_DEPTH, ARROW_PIECES = 3.2, 7, 30
ARROW_PLACE = floor.scaled(0.68, 20, 21)
RECOVERY_PLACE = floor.scaled(0.9781, 0.7, -3.7016)


def arrow_back() -> bytes:
	"""A standing arrow that runs round against the clock, in convex pieces."""
	start, end, middle = -150, 140, 22

	def at(radius, i):
		angle = math.radians(start + (end - start) * i / ARROW_PIECES)
		return (middle + radius * math.cos(angle), middle + radius * math.sin(angle))

	pieces = [floor.hull([at(20, i), at(20, i + 1), at(11, i), at(11, i + 1)])
		for i in range(ARROW_PIECES)]
	tip, (x, y) = math.radians(start), at(15.5, 0)
	pieces.append([at(27, 0), at(4, 0), (x + 15 * math.sin(tip), y - 15 * math.cos(tip))])

	fl, width = floor.Floor((44, 60)), 44
	flat = lambda points, v: [fl.p(width - x, v, width - y) for x, y in points]
	ys = [y for piece in pieces for _, y in flat(piece, 0)]
	lines, sides, fronts = [], [], []
	for piece in pieces:
		whole = floor.hull(flat(piece, 0) + flat(piece, ARROW_DEPTH))
		lines.append((floor.grow(whole, ARROW_LINE), floor.BLACK))
		sides.append((whole, solid(_mix(ARROW[1], BLACK, 0.3))))
		fronts.append((flat(piece, 0), ("linear", min(ys), max(ys), *ARROW)))
	return floor.icon(lines + sides + fronts)


def recovery() -> bytes:
	drive = info.haiku_drive(modern.haiku_icon(info.HAIKU_MOUNT_SERVER))
	return floor.icon((), [(floor.icon((), [(drive, floor.IDENTITY),
		(arrow_back(), ARROW_PLACE)]), RECOVERY_PLACE)])


# --- writing ----------------------------------------------------------------------

FONT = "Haiku's sheet and FontDemo's A, with R5's label"
SHEET = "Haiku's sheet of the newer format, with R5's label"
TYPES = (
	("application/x-font-ttf", lambda: font("TTF"), FONT, True),
	("application/x-font-otf", lambda: font("OTF"), FONT, True),
	("application/font-woff", lambda: font("WOFF"), FONT, True),
	("application/font-woff2", lambda: font("WOFF"), FONT, True),
	("application/epub+zip", book, "A thick book with a ribbon", False),
	("application/msword", lambda: office("application/pdf", 3, BLUE, "DOC"), SHEET, True),
	("application/vnd.ms-excel",
		lambda: office(OPEN_XML + "spreadsheetml.sheet", 4, GREEN, "XLS"), SHEET, True),
	("application/vnd.ms-powerpoint",
		lambda: office(OPEN_XML + "presentationml.presentation", 4, ORANGE, "PPT"), SHEET, True),
)


def with_icon(text: str, resource: str, data: bytes, what: str, haiku_shapes: bool) -> str:
	"""`text` with its icon snippet replaced, or added at the end."""
	block = ("// SPDX-SnippetBegin\n"
		f"// SPDX-SnippetCopyrightText: {info.R5}\n"
		+ ("// SPDX-SnippetCopyrightText: Haiku, Inc.\n" if haiku_shapes else "")
		+ "// SPDX-License-Identifier: MIT\n"
		f"// {what} (owner, 29 Dec 2026).\n"
		"// Written by scripts/generate-file-type-icons.py; do not edit the bytes by hand.\n"
		f"resource{resource} {{\n" + floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n")
	new, count = re.subn(r"^// SPDX-SnippetBegin\n(?:^//[^\n]*\n)+^resource"
		+ re.escape(resource) + r" \{\n.*?^\};\n^// SPDX-SnippetEnd\n",
		lambda _: block, text, flags=re.S | re.M)
	return new if count else text.rstrip("\n") + "\n\n" + block


def main() -> int:
	check, status = "--check" in sys.argv[1:], 0
	wanted = [(packages.MIME_DB / mime, '(6, "META:ICON") #\'VICN\' array', draw(), what, haiku)
		for mime, draw, what, haiku in TYPES]
	wanted.append((RECOVERY, " vector_icon", recovery(), "Haiku's drive with R5's arrow back",
		True))
	for path, resource, data, what, haiku in wanted:
		live = path.read_text(encoding="utf-8")
		text = with_icon(live, resource, data, what, haiku)
		if check:
			print(f"{path.name}: " + ("current" if live == text
				else "differs; run scripts/generate-file-type-icons.py"))
			status |= live != text
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{path.name}: {len(data)} bytes")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
