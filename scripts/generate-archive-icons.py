#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the icons of archives (docs/ICONS.md, "Archives";
docs/design/ICON-PERSPECTIVE.md, section 32; owner, 23 Dec 2026).

Tracker opens an archive as a folder, so an archive looks like one: Haiku's
folder with the back in a colour of its own, a light front, and the letters of
the format on the front.

Writes the META:ICON of the files in distro/mime_db. A file that is not there
yet starts as Haiku's, read from git.

    python scripts/generate-archive-icons.py           write the files
    python scripts/generate-archive-icons.py --check   compare, status 1 if one differs
"""
from __future__ import annotations

import importlib.util
import pathlib

SCRIPTS = pathlib.Path(__file__).resolve().parent


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


packages = _load("package_icons", "generate-package-icons.py")
documents = _load("document_icons", "generate-writan-icons.py")
floor, _mix, _at = packages.floor, packages._mix, packages._at
WHITE, SHADE = packages.WHITE, packages.SHADE

FOLDER = "application/x-vnd.be-directory"
FOLDER_SHAPES = 8	# of Haiku's folder: the shapes that stay, by place
SHADOW_AND_LINES, PAPERS = (0, 1, 2), (4, 5)
# The two parts that get a colour, with the points of Haiku's shapes
BACK = [(26, 8), (14, 41), (42, 58), (60, 12), (48, 10), (44, 12)]
FRONT = [(3, 15), (38, 30), (42, 59), (13, 41)]
FRONT_EDGE = [(3, 15), (38, 30), (42, 59), (40.5, 28)]
LIGHT = 0.74		# how much white the front has
LETTERS_DARK = 0.35	# how much black the letters have
LETTER_HEIGHT, LETTERS_DOWN = 0.46, 0.02	# parts of the front's height
# by the number of letters: their width, and the width of the line in pixels
LETTER_SIZES = {2: (0.74, 4), 3: (0.6, 3)}

# MIME type, letters, colour
FORMATS = (
	("application/zip", "ZIP", (0x00, 0xA3, 0xE0)),
	("application/x-7z-compressed", "7Z", (0x5B, 0x4B, 0xE0)),
	("application/x-rar", "RAR", (0xF0, 0x38, 0x6B)),
	("application/x-tar", "TAR", (0x00, 0xA8, 0x78)),
	("application/x-gzip", "GZ", (0x12, 0xB5, 0xB0)),
	("application/x-bzip2", "BZ2", (0x8A, 0x3F, 0xFC)),
	("application/x-xz", "XZ", (0x6C, 0xB5, 0x2D)),
	("application/zstd", "ZST", (0xD6, 0x30, 0xC4)),
	("application/x-lzip", "LZ", (0x2E, 0x7D, 0xF6)),
	("application/x-lharc", "LHA", (0xE8, 0x50, 0x3A)),
	("application/x-xar", "XAR", (0x0E, 0x8F, 0x6E)),
	("application/vnd.ms-cab-compressed", "CAB", (0x4C, 0x6F, 0xFF)),
)


def _letters(letters: str, colour) -> bytes:
	"""The letters on the front of the folder, along its edges."""
	unit = LETTER_HEIGHT / 7
	width, line = LETTER_SIZES[len(letters)]
	paths = []
	for stroke in documents.label_strokes(letters, 0, 0):
		points = [sum((_at(FRONT, 0.5 + p[i] * unit * width,
			0.5 + (p[i + 1] - 3.5) * unit + LETTERS_DOWN) for i in (0, 2, 4)), ())
			for p in stroke]
		paths.append(documents.path_bytes(points, False))
	return documents.hvif([documents.solid(*colour)], paths,
		[documents.shape(0, list(range(len(paths))), (0.0, 4.0), stroke=line)])


def archive_icon(haiku_folder: bytes, letters: str, colour) -> bytes:
	def kept(shapes):
		return floor.subset(haiku_folder, shapes, FOLDER_SHAPES)

	front = _mix(colour, WHITE, LIGHT)
	back = [(BACK, floor.linear(BACK, _mix(colour, WHITE, 0.3), _mix(colour, SHADE, 0.45)))]
	fronts = [(FRONT, floor.linear(FRONT, _mix(front, WHITE, 0.35), front)),
		(FRONT_EDGE, floor.solid(_mix(front, SHADE, 0.45)))]
	return floor.icon((), [(layer, floor.IDENTITY) for layer in (
		kept(SHADOW_AND_LINES), floor.icon(back), kept(PAPERS), floor.icon(fronts),
		_letters(letters, _mix(colour, SHADE, LETTERS_DARK)))])


def main() -> int:
	folder = packages._icon_bytes(packages.info.haiku_text(packages.HAIKU_MIME_DB + FOLDER))
	return packages.write_types([(mime, archive_icon(folder, letters, colour),
		"Haiku's folder in a color, with R5's letters", True)
		for mime, letters, colour in FORMATS], "generate-archive-icons.py")


if __name__ == "__main__":
	raise SystemExit(main())
