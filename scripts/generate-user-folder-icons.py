#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the icons of a person's standard folders and of the shared folder
(docs/ICONS.md, "Standard folder icons"; owner, 10 and 23 Dec 2026).

Each icon is Haiku's folder as Tracker draws it on the home folder (the
first eight shapes of R_HomeDirIcon, from distro/icons/standard_icons.inc)
with a badge at the lower left, as large as the floppy on Haiku's
Downloads folder. The badge is a whole icon,
unmodified, scaled down by a shape transform:

- Documents: the R5 document sheet, Haiku's PDF document icon without its
  flag (haiku/src/data/mime_db/application/pdf, read from git), as the
  Writan document icons (scripts/generate-writan-icons.py), without a label.
- Pictures, Music: Haiku's File_Image_3 and File_Audio artwork, the HVIF
  exports in distro/icons/haiku-file-icons (darealshinji/haiku-icons, commit
  e67ecc1ac7).
- Videos: the clapperboard of the video file, from
  scripts/generate-computer-icons.py (owner, 23 Dec 2026; until then
  Haiku's video tape).
- Shared: two people, drawn here (docs/design/ICON-PERSPECTIVE.md,
  section 30, "S1").

Downloads is Tracker's R_DownloadDirIcon, written by
scripts/generate-tracker-folder-icons.py.

Writes distro/icons/user_folder_icons.inc. --check only compares.
Run from the repository root, from Windows Python or WSL.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import re
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
_spec = importlib.util.spec_from_file_location("floor_icon",
	ROOT / "scripts" / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)
ICONS = ROOT / "distro" / "icons"
STANDARD = ICONS / "standard_icons.inc"
SOURCES = ICONS / "haiku-file-icons"
OUTPUT = ICONS / "user_folder_icons.inc"

MAGIC = b"ncif"
FOLDER_SHAPES = 8
	# R_HomeDirIcon: eight folder shapes, then the house
BADGE_SCALE = 0.60
	# The badge covers as much of the icon as the floppy and arrow on
	# Downloads (owner, 10 Dec 2026: "follow the floppy"; measured on the
	# drawn pixels at 256 px, 0.60 for all four badges).
BADGE_LEFT = 1.0
BADGE_BOTTOM = 61.0
	# Its lower left corner, in the 64 unit icon, where the floppy sits.

FOLDERS = (
	("kDocumentsFolderIcon", "Documents", "pdf-sheet"),
	("kPicturesFolderIcon", "Pictures", "File_Image_3"),
	("kVideosFolderIcon", "Videos", "clapperboard"),
	("kMusicFolderIcon", "Music", "File_Audio"),
	("kSharedFolderIcon", "Shared", "two people"),
)

LINE = 4						# the black line's stroke, as Haiku's badges
HEAD = ((245, 245, 245), (190, 170, 150))
# Half of a person from the shoulder down, on the right, after the person on
# Haiku's People folder; the other half is its mirror image
BODY = ((3.5, 9.2), (6, 11), (6, 18), (4, 20.5), (4, 31))
# The two people on Shared, back to front: the middle, the top, the size and
# the clothes; the front one has the colours of Haiku's
PEOPLE = (
	(19.5, 36.0, 0.74, ((120, 190, 255), (20, 90, 215))),
	(9.0, 35.0, 0.8, ((255, 205, 110), (250, 98, 6))),
)


# --- reading -----------------------------------------------------------------

def float24_read(data: bytes) -> float:
	value = (data[0] << 16) | (data[1] << 8) | data[2]
	if value == 0:
		return 0.0
	sign = (value >> 23) & 1
	exponent = (value >> 17) & 63
	mantissa = value & 0x1FFFF
	bits = (sign << 31) | ((exponent - 32 + 127) << 23) | (mantissa << 6)
	return struct.unpack(">f", struct.pack(">I", bits))[0]


def float24_write(value: float) -> bytes:
	if value == 0.0:
		return b"\0\0\0"
	bits = struct.unpack(">I", struct.pack(">f", value))[0]
	sign = (bits >> 31) & 1
	exponent = ((bits >> 23) & 0xFF) - 127 + 32
	mantissa = (bits >> 6) & 0x1FFFF
	if exponent < 0 or exponent > 63:
		raise SystemExit(f"float {value} does not fit in 24 bits")
	packed = (sign << 23) | (exponent << 17) | mantissa
	return bytes(((packed >> 16) & 255, (packed >> 8) & 255, packed & 255))


class Cursor:
	def __init__(self, data: bytes) -> None:
		self.data = data
		self.at = 0

	def u8(self) -> int:
		if self.at >= len(self.data):
			raise SystemExit("HVIF ended early")
		value = self.data[self.at]
		self.at += 1
		return value

	def take(self, count: int) -> bytes:
		if self.at + count > len(self.data):
			raise SystemExit("HVIF ended early")
		value = self.data[self.at:self.at + count]
		self.at += count
		return value

	def take_coords(self, count: int) -> None:
		"""Skip control points: only the points on the path count for the
		bounds."""
		for _ in range(count):
			if self.u8() & 128:
				self.u8()

	def coord_value(self) -> float:
		value = self.u8()
		if value & 128:
			return (((value & 127) << 8) | self.u8()) / 102.0 - 128.0
		return value - 32.0


class Shape:
	def __init__(self, style: int, paths: list, matrix: list, lod: tuple | None,
			transformers: bytes, hinting: bool) -> None:
		self.style = style
		self.paths = paths
		self.matrix = matrix
		self.lod = lod
		self.transformers = transformers
		self.hinting = hinting


class Icon:
	def __init__(self, styles: list, paths: list, shapes: list) -> None:
		self.styles = styles
		self.paths = paths
		self.shapes = shapes


IDENTITY = [1.0, 0.0, 0.0, 1.0, 0.0, 0.0]


def multiply(first: list, second: list) -> list:
	"""first, then second; x' = a x + c y + e, y' = b x + d y + f."""
	a1, b1, c1, d1, e1, f1 = first
	a2, b2, c2, d2, e2, f2 = second
	return [a1 * a2 + b1 * c2, a1 * b2 + b1 * d2, c1 * a2 + d1 * c2,
		c1 * b2 + d1 * d2, e1 * a2 + f1 * c2 + e2, e1 * b2 + f1 * d2 + f2]


def parse(data: bytes) -> tuple[Icon, list]:
	"""The icon, and the points on each path (for the bounds)."""
	cur = Cursor(data)
	if cur.take(4) != MAGIC:
		raise SystemExit("not HVIF")
	styles = []
	for _ in range(cur.u8()):
		start = cur.at
		kind = cur.u8()
		if kind == 1:
			cur.take(4)
		elif kind == 3:
			cur.take(3)
		elif kind == 4:
			cur.take(2)
		elif kind == 5:
			cur.take(1)
		elif kind == 2:
			cur.u8()
			flags = cur.u8()
			stops = cur.u8()
			if flags & 2:
				cur.take(18)
			for _ in range(stops):
				cur.u8()
				if flags & 16:
					cur.take(1 if flags & 4 else 2)
				else:
					cur.take(3 if flags & 4 else 4)
		else:
			raise SystemExit(f"unknown style type {kind}")
		styles.append(data[start:cur.at])
	paths = []
	points = []
	for _ in range(cur.u8()):
		start = cur.at
		flags = cur.u8()
		count = cur.u8()
		own = []
		if flags & 8:
			for _ in range(count):
				own.append((cur.coord_value(), cur.coord_value()))
		elif flags & 4:
			commands = cur.take((count + 3) // 4)
			x = y = 0.0
			for index in range(count):
				command = (commands[index // 4] >> ((index % 4) * 2)) & 3
				if command == 0:
					x = cur.coord_value()
				elif command == 1:
					y = cur.coord_value()
				elif command == 2:
					x, y = cur.coord_value(), cur.coord_value()
				else:
					x, y = cur.coord_value(), cur.coord_value()
					cur.take_coords(4)
				own.append((x, y))
		else:
			for _ in range(count):
				own.append((cur.coord_value(), cur.coord_value()))
				cur.take_coords(4)
		paths.append(data[start:cur.at])
		points.append(own)
	shapes = []
	for _ in range(cur.u8()):
		if cur.u8() != 10:
			raise SystemExit("unknown shape type")
		style = cur.u8()
		shape_paths = [cur.u8() for _ in range(cur.u8())]
		flags = cur.u8()
		matrix = list(IDENTITY)
		if flags & 2:
			matrix = [float24_read(cur.take(3)) for _ in range(6)]
		if flags & 32:
			matrix = multiply(matrix,
				[1.0, 0.0, 0.0, 1.0, cur.coord_value(), cur.coord_value()])
		lod = None
		if flags & 8:
			lod = (cur.u8(), cur.u8())
		transformers = b""
		if flags & 16:
			start = cur.at
			for _ in range(cur.u8()):
				kind = cur.u8()
				if kind == 20:
					cur.take(18)
				elif kind == 22:
					cur.take(27)
				elif kind in (21, 23):
					cur.take(3)
				else:
					raise SystemExit(f"unknown transformer {kind}")
			transformers = data[start:cur.at]
		shapes.append(Shape(style, shape_paths, matrix, lod, transformers,
			bool(flags & 4)))
	if cur.at != len(data):
		raise SystemExit("bytes left after the shapes")
	return Icon(styles, paths, shapes), points


def write(icon: Icon) -> bytes:
	for name, items in (("styles", icon.styles), ("paths", icon.paths),
			("shapes", icon.shapes)):
		if len(items) > 255:
			raise SystemExit(f"more than 255 {name}")
	out = bytearray(MAGIC)
	out.append(len(icon.styles))
	for style in icon.styles:
		out += style
	out.append(len(icon.paths))
	for path in icon.paths:
		out += path
	out.append(len(icon.shapes))
	for shape in icon.shapes:
		out += bytes((10, shape.style, len(shape.paths), *shape.paths))
		identity = all(abs(a - b) < 1e-6
			for a, b in zip(shape.matrix, IDENTITY))
		flags = (0 if identity else 2) | (4 if shape.hinting else 0) \
			| (8 if shape.lod else 0) | (16 if shape.transformers else 0)
		out.append(flags)
		if not identity:
			for value in shape.matrix:
				out += float24_write(value)
		if shape.lod:
			out += bytes(shape.lod)
		out += shape.transformers
	return bytes(out)


def prune(icon: Icon) -> Icon:
	"""Leave out the styles and paths no shape uses."""
	styles = sorted({shape.style for shape in icon.shapes})
	paths = sorted({path for shape in icon.shapes for path in shape.paths})
	style_map = {old: new for new, old in enumerate(styles)}
	path_map = {old: new for new, old in enumerate(paths)}
	shapes = [Shape(style_map[s.style], [path_map[p] for p in s.paths],
		s.matrix, s.lod, s.transformers, s.hinting) for s in icon.shapes]
	return Icon([icon.styles[i] for i in styles],
		[icon.paths[i] for i in paths], shapes)


def bounds(icon: Icon, points: list) -> tuple:
	xs = []
	ys = []
	for shape in icon.shapes:
		a, b, c, d, e, f = shape.matrix
		for path in shape.paths:
			for x, y in points[path]:
				xs.append(a * x + c * y + e)
				ys.append(b * x + d * y + f)
	return min(xs), min(ys), max(xs), max(ys)


def with_badge(folder: Icon, badge: Icon, badge_points: list | None) -> Icon:
	"""The badge at BADGE_SCALE, its lower left corner at BADGE_LEFT,
	BADGE_BOTTOM. Without points the badge is drawn at its place already."""
	place = IDENTITY
	if badge_points is not None:
		x0, y0, x1, y1 = bounds(badge, badge_points)
		place = [BADGE_SCALE, 0.0, 0.0, BADGE_SCALE,
			BADGE_LEFT - x0 * BADGE_SCALE, BADGE_BOTTOM - y1 * BADGE_SCALE]
	style_offset = len(folder.styles)
	path_offset = len(folder.paths)
	shapes = list(folder.shapes)
	for shape in badge.shapes:
		shapes.append(Shape(shape.style + style_offset,
			[path + path_offset for path in shape.paths],
			multiply(shape.matrix, place), shape.lod, shape.transformers,
			shape.hinting))
	return prune(Icon(folder.styles + badge.styles,
		folder.paths + badge.paths, shapes))


# --- sources -----------------------------------------------------------------

def inc_bytes(text: str, name: str) -> bytes:
	match = re.search(r"static const uint8 " + name + r"\[\] = \{(.*?)\};",
		text, re.S)
	if match is None:
		raise SystemExit(f"{name} not found in {STANDARD.name}")
	return bytes(int(value, 16)
		for value in re.findall(r"0x([0-9a-fA-F]{2})", match.group(1)))


def haiku_folder() -> Icon:
	icon, _ = parse(inc_bytes(STANDARD.read_text(encoding="utf-8"),
		"kHomeIcon"))
	if len(icon.shapes) != FOLDER_SHAPES + 5:
		raise SystemExit("R_HomeDirIcon changed: not eight folder shapes "
			"and five house shapes")
	return Icon(icon.styles, icon.paths, icon.shapes[:FOLDER_SHAPES])


def pdf_sheet() -> tuple[Icon, list]:
	text = subprocess.run(["git", "show",
		"HEAD:haiku/src/data/mime_db/application/pdf"], cwd=ROOT,
		check=True, capture_output=True, text=True).stdout
	block = text[text.index('"META:ICON"'):]
	block = block[:block.index("};")]
	icon, points = parse(bytes.fromhex(
		"".join(re.findall(r'\$"([0-9A-Fa-f]+)"', block))))
	# The flag is the last three shapes, as generate-writan-icons.py
	# checks: its outline, its red fill and the letters.
	flag = icon.shapes[-3:]
	if not any(b"\xff\x6d\x6d" in icon.styles[shape.style] for shape in flag):
		raise SystemExit("Haiku's PDF icon changed: the flag is not last")
	return Icon(icon.styles, icon.paths, icon.shapes[:-3]), points


def two_people() -> Icon:
	"""Two standing people, one a little behind the other."""
	parts = []
	for x, y, size, clothes in PEOPLE:
		half = list(BODY)
		body = [(x + side * a * size, y + b * size)
			for side, points in ((1, half), (-1, half[::-1])) for a, b in points]
		head = [(x + 4 * size * math.cos(a), y + (4.5 + 4 * math.sin(a)) * size)
			for a in (math.tau * i / 28 for i in range(28))]
		for shape, colours in ((body, clothes), (head, HEAD)):
			parts += [(shape, floor.BLACK, LINE),
				(shape, floor.linear(shape, *colours))]
	return parse(floor.icon(parts))[0]


def badge(name: str) -> tuple[Icon, list | None]:
	if name == "pdf-sheet":
		return pdf_sheet()
	if name == "clapperboard":
		spec = importlib.util.spec_from_file_location("computer_icons",
			ROOT / "scripts" / "generate-computer-icons.py")
		computer = importlib.util.module_from_spec(spec)
		spec.loader.exec_module(computer)
		return parse(computer.clapperboard())
	if name == "two people":
		return two_people(), None
	return parse((SOURCES / f"{name}.hvif").read_bytes())


def inc_text(icons: list) -> str:
	lines = [
		"// Generated by scripts/generate-user-folder-icons.py. Do not edit.",
		"// Haiku's folder from Tracker's R_HomeDirIcon (Open Tracker license,",
		"// distro/icons/TRACKER_ICON_NOTICE.txt) with an unmodified Haiku icon",
		"// as the badge, scaled by a shape transform (MIT,",
		"// distro/icons/HAIKU_ICON_NOTICE.txt). The clapperboard on Videos and the",
		"// two people on Shared are R5's (MIT, copyright 2026 R5 Operating System",
		"// Contributors). Do not add a license header to this file.",
		"",
	]
	for (name, label, source), data in icons:
		lines.append(f"// {label}: the folder with {source}")
		lines.append(f"static const uint8 {name}[] = {{")
		for start in range(0, len(data), 12):
			chunk = data[start:start + 12]
			lines.append("\t" + " ".join(f"0x{b:02x}," for b in chunk))
		lines.append("};")
		lines.append(f"static const size_t {name}Size = {len(data)};")
		lines.append("")
	return "\n".join(lines)


def main() -> int:
	check = "--check" in sys.argv[1:]
	folder = haiku_folder()
	icons = []
	for entry in FOLDERS:
		badge_icon, badge_points = badge(entry[2])
		data = write(with_badge(folder, badge_icon, badge_points))
		parse(data)
		icons.append((entry, data))
	text = inc_text(icons)
	if check:
		current = OUTPUT.read_text(encoding="utf-8") if OUTPUT.exists() else ""
		if current != text:
			print(f"{OUTPUT.relative_to(ROOT)} is not up to date")
			return 1
		print(f"{OUTPUT.relative_to(ROOT)} is up to date")
		return 0
	OUTPUT.write_text(text, encoding="utf-8", newline="\n")
	for (name, _, _), data in icons:
		print(f"{name}: {len(data)} bytes")
	return 0


if __name__ == "__main__":
	sys.exit(main())
