#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""Generate Writan's document icons (docs/design/WRITAN.md, "Look"; docs/WRITAN.md).

Writan's program icon is written by scripts/generate-writan-icon.py since
20 Dec 2026; the tile this script made before is still the base of
Sendan's icon (scripts/generate-sendan-icon.py uses the helpers here and
scripts/build_writan_svg.py).

- The document icons: Haiku's PDF document icon (MIT) without its PDF flag,
  with a label at the lower right naming the format in white on a colour.
  At 16 and 22 pixels only the colour shows. Written to
  distro/artwork/writan-document-<format>.hvif, and the text/plain, text/rtf
  OpenDocument text and Word document types in distro/mime_db get theirs
  (DOCX since Writan round 4).

Haiku's PDF icon is read from the Haiku tree in git
(haiku/src/data/mime_db/application/pdf). Run from the repository root.
"""
from __future__ import annotations

import pathlib
import re
import struct
import subprocess


ROOT = pathlib.Path(__file__).resolve().parents[1]
MIME_DIR = ROOT / "distro" / "mime_db"

STYLE_SOLID = 1
STYLE_GRADIENT = 2
STYLE_SOLID_NO_ALPHA = 3
SHAPE_PATH = 10
SHAPE_FLAG_LOD = 1 << 3
SHAPE_FLAG_TRANSFORMERS = 1 << 4
TRANSFORMER_PERSPECTIVE = 22
TRANSFORMER_STROKE = 23
PATH_FLAG_CLOSED = 1 << 1
ROUND_CAP_JOIN = (2 << 4) | 2

# Label colours (owner, 2 Dec 2026) and letters.
DOCUMENTS = {
	"docx": ((0x2B, 0x6C, 0xD6), "DOCX"),
	"odt": ((0x1F, 0x9D, 0x55), "ODT"),
	"rtf": ((0x7C, 0x5C, 0xC4), "RTF"),
	"txt": ((0x6B, 0x72, 0x80), "TXT"),
}


# --- HVIF writing ------------------------------------------------------------

def write_coord(value: float) -> bytes:
	if -32.0 <= value <= 95.0 and abs(value - round(value)) < 1e-4:
		return bytes([int(round(value)) + 32])
	encoded = int(round((value + 128.0) * 102.0))
	encoded = max(0, min(32767, encoded))
	return bytes([0x80 | ((encoded >> 8) & 0x7F), encoded & 0xFF])


def write_float_24(value: float) -> bytes:
	if value == 0.0:
		return b"\x00\x00\x00"
	bits = struct.unpack("<I", struct.pack("<f", value))[0]
	sign = (bits & 0x80000000) >> 31
	exponent = ((bits & 0x7F800000) >> 23) - 127
	mantissa = bits & 0x007FFFFF
	if exponent >= 32 or exponent < -32:
		return b"\x00\x00\x00"
	short = ((sign << 23) | ((exponent + 32) << 17) | (mantissa >> 6)) & 0xFFFFFF
	return bytes([(short >> 16) & 0xFF, (short >> 8) & 0xFF, short & 0xFF])


Point = tuple  # (x, y, in_x, in_y, out_x, out_y)


def path_bytes(points: list, closed: bool) -> bytes:
	data = bytes([PATH_FLAG_CLOSED if closed else 0, len(points)])
	for point in points:
		for value in point:
			data += write_coord(value)
	return data


def solid(r: int, g: int, b: int, a: int = 255) -> bytes:
	if a == 255:
		return bytes([STYLE_SOLID_NO_ALPHA, r, g, b])
	return bytes([STYLE_SOLID, r, g, b, a])


def gradient(matrix: tuple, stops: list) -> bytes:
	data = bytes([STYLE_GRADIENT, 0, 2, len(stops)])
	for value in matrix:
		data += write_float_24(value)
	for offset, (r, g, b) in stops:
		data += bytes([int(round(offset * 255)), r, g, b, 255])
	return data


def shape(style: int, paths: list, lod: tuple | None = None,
		stroke: int | None = None) -> bytes:
	flags = 0
	extra = b""
	if lod is not None:
		flags |= SHAPE_FLAG_LOD
		extra += bytes([int(round(lod[0] * 63.75)), int(round(lod[1] * 63.75))])
	if stroke is not None:
		flags |= SHAPE_FLAG_TRANSFORMERS
		extra += bytes([1, TRANSFORMER_STROKE, stroke + 128, ROUND_CAP_JOIN, 4])
	return bytes([SHAPE_PATH, style, len(paths), *paths, flags]) + extra


def hvif(styles: list, paths: list, shapes: list) -> bytes:
	data = b"ncif" + bytes([len(styles)]) + b"".join(styles)
	data += bytes([len(paths)]) + b"".join(paths)
	data += bytes([len(shapes)]) + b"".join(shapes)
	return data


def hvif_hex(data: bytes) -> str:
	return "\n".join('\t$"' + data[i:i + 32].hex().upper() + '"'
		for i in range(0, len(data), 32))


# --- Geometry ----------------------------------------------------------------

K = 0.5522847498


def line_point(x: float, y: float) -> Point:
	return (x, y, x, y, x, y)


def rounded_rect(x: float, y: float, w: float, h: float, r: float) -> list:
	"""Clockwise (on screen) rounded rectangle as HVIF points."""
	if r <= 0:
		return [line_point(x, y), line_point(x + w, y),
			line_point(x + w, y + h), line_point(x, y + h)]
	c = r * K
	return [
		(x + r, y, x + r - c, y, x + r, y),
		(x + w - r, y, x + w - r, y, x + w - r + c, y),
		(x + w, y + r, x + w, y + r - c, x + w, y + r),
		(x + w, y + h - r, x + w, y + h - r, x + w, y + h - r + c),
		(x + w - r, y + h, x + w - r + c, y + h, x + w - r, y + h),
		(x + r, y + h, x + r, y + h, x + r - c, y + h),
		(x, y + h - r, x, y + h - r + c, x, y + h - r),
		(x, y + r, x, y + r, x, y + r - c),
	]


# --- Program icon ------------------------------------------------------------

def subpath_points(subpath: list, scale: float) -> list:
	"""One subpath of scripts/build_writan_svg.py ('M', 'L', 'Q', 'C'), as
	HVIF points, closed. A quadratic becomes the same cubic."""
	ring = []
	for op, points in subpath:
		points = [(x * scale, y * scale) for x, y in points]
		if op in ("M", "L"):
			ring.append(line_point(*points[0]))
			continue
		x0, y0 = ring[-1][0], ring[-1][1]
		if op == "Q":
			(qx, qy), (x, y) = points
			c1 = (x0 + 2 / 3 * (qx - x0), y0 + 2 / 3 * (qy - y0))
			c2 = (x + 2 / 3 * (qx - x), y + 2 / 3 * (qy - y))
		else:
			c1, c2, (x, y) = points
		ring[-1] = ring[-1][:4] + c1
		ring.append((x, y) + c2 + (x, y))
	first, last = ring[0], ring[-1]
	if len(ring) > 1 and abs(last[0] - first[0]) < 1e-6 \
			and abs(last[1] - first[1]) < 1e-6:
		ring[0] = (first[0], first[1], last[2], last[3], first[4], first[5])
		ring.pop()
	return ring


def linear(p0: tuple, p1: tuple, scale: float) -> tuple:
	"""The HVIF matrix of a linear gradient from p0 to p1 (flat units), from
	gradient space (-64..64 along x)."""
	dx = (p1[0] - p0[0]) * scale / 128.0
	dy = (p1[1] - p0[1]) * scale / 128.0
	cx = (p0[0] + p1[0]) * scale / 2
	cy = (p0[1] + p1[1]) * scale / 2
	return (dx, dy, -dy, dx, cx, cy)


def perspective(matrix: tuple, scale: float) -> bytes:
	"""HVIF's perspective transformer: the homography of the design (flat
	200 x 200 to a 256 box, row by row), for paths in flat units times scale
	and an icon of 64 units. Written in agg::trans_perspective order."""
	a, b, c, d, e, f, g, h, i = matrix
	row = ((a / scale / 4, b / scale / 4, c / 4),
		(d / scale / 4, e / scale / 4, f / 4),
		(g / scale, h / scale, i))
	order = (row[0][0], row[1][0], row[2][0], row[0][1], row[1][1], row[2][1],
		row[0][2], row[1][2], row[2][2])
	return bytes([TRANSFORMER_PERSPECTIVE]) + b"".join(
		write_float_24(value) for value in order)


# --- Document icons ----------------------------------------------------------

def read_coord(data: bytes, i: int) -> int:
	return i + (2 if data[i] & 0x80 else 1)


def split_hvif(data: bytes) -> tuple:
	"""Styles, paths and shapes of an HVIF icon, each as a list of bytes."""
	if data[:4] != b"ncif":
		raise SystemExit("not an HVIF icon")
	i = 4
	styles = []
	count = data[i]
	i += 1
	for _ in range(count):
		start = i
		kind = data[i]
		i += 1
		if kind == 1:
			i += 4
		elif kind == 2:
			flags, stops = data[i + 1], data[i + 2]
			i += 3
			if flags & 2:
				i += 18
			alpha = not flags & 4
			gray = flags & 16
			size = (2 if gray else 4) if alpha else (1 if gray else 3)
			i += stops * (1 + size)
		elif kind == 3:
			i += 3
		elif kind == 4:
			i += 2
		elif kind == 5:
			i += 1
		else:
			raise SystemExit(f"unknown style {kind}")
		styles.append(data[start:i])
	paths = []
	count = data[i]
	i += 1
	for _ in range(count):
		start = i
		flags, points = data[i], data[i + 1]
		i += 2
		if flags & 8:
			for _ in range(points * 2):
				i = read_coord(data, i)
		elif flags & 4:
			commands = data[i:i + (points + 3) // 4]
			i += (points + 3) // 4
			for n in range(points):
				command = (commands[n // 4] >> ((n % 4) * 2)) & 3
				for _ in range((1, 1, 2, 6)[command]):
					i = read_coord(data, i)
		else:
			for _ in range(points * 6):
				i = read_coord(data, i)
		paths.append(data[start:i])
	shapes = []
	count = data[i]
	i += 1
	for _ in range(count):
		start = i
		i += 1
		i += 2 + data[i + 1]
		flags = data[i]
		i += 1
		if flags & 2:
			i += 18
		elif flags & 32:
			i = read_coord(data, read_coord(data, i))
		if flags & 8:
			i += 2
		if flags & 16:
			transformers = data[i]
			i += 1
			for _ in range(transformers):
				kind = data[i]
				i += 1
				i += {20: 18, 21: 3, 22: 27, 23: 3}[kind]
		shapes.append(data[start:i])
	if i != len(data):
		raise SystemExit("HVIF icon not read to its end")
	return styles, paths, shapes


def shape_style(shape_data: bytes) -> int:
	return shape_data[1]


def haiku_pdf_icon() -> bytes:
	text = subprocess.run(["git", "show",
		"HEAD:haiku/src/data/mime_db/application/pdf"], cwd=ROOT,
		check=True, capture_output=True, text=True).stdout
	block = text[text.index('"META:ICON"'):]
	block = block[:block.index("};")]
	return bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]+)"', block)))


def letter_strokes(letter: str, x: float, y: float) -> list:
	"""Open strokes of one capital in a 4 by 7 box at (x, y)."""
	def P(px, py):
		return line_point(x + px, y + py)

	def C(px, py, ix, iy, ox, oy):
		return (x + px, y + py, x + ix, y + iy, x + ox, y + oy)

	if letter == "T":
		return [[P(0, 0), P(4, 0)], [P(2, 0), P(2, 7)]]
	if letter == "X":
		return [[P(0, 0), P(4, 7)], [P(4, 0), P(0, 7)]]
	if letter == "F":
		return [[P(4, 0), P(0, 0), P(0, 7)], [P(0, 3.5), P(3, 3.5)]]
	if letter == "R":
		return [[P(0, 7), P(0, 0), C(2.3, 0, 2.3, 0, 4.1, 0),
			C(2.3, 3.5, 4.1, 3.5, 0, 3.5), P(0, 3.5)],
			[P(2, 3.5), P(4, 7)]]
	if letter == "O":
		k = K
		return [[C(2, 0, 2 - 2 * k, 0, 2 + 2 * k, 0),
			C(4, 3.5, 4, 3.5 - 3.5 * k, 4, 3.5 + 3.5 * k),
			C(2, 7, 2 + 2 * k, 7, 2 - 2 * k, 7),
			C(0, 3.5, 0, 3.5 + 3.5 * k, 0, 3.5 - 3.5 * k),
			C(2, 0, 2 - 2 * k, 0, 2, 0)]]
	if letter == "D":
		return [[P(0, 7), P(0, 0), C(1.6, 0, 1.6, 0, 4.4, 0),
			C(1.6, 7, 4.4, 7, 1.6, 7), P(0, 7)]]
	if letter == "C":
		return [[C(4, 1, 4, 1, 3.2, -0.2), C(0, 3.5, 0, 0, 0, 7),
			C(4, 6, 3.2, 7.2, 4, 6)]]
	# The capitals and digits of scripts/generate-archive-icons.py.
	if letter == "Z":
		return [[P(0, 0), P(4, 0), P(0, 7), P(4, 7)]]
	if letter == "I":
		return [[P(2, 0), P(2, 7)]]
	if letter == "L":
		return [[P(0, 0), P(0, 7), P(4, 7)]]
	if letter == "H":
		return [[P(0, 0), P(0, 7)], [P(4, 0), P(4, 7)], [P(0, 3.5), P(4, 3.5)]]
	if letter == "A":
		return [[P(0, 7), P(2, 0), P(4, 7)], [P(0.8, 4.8), P(3.2, 4.8)]]
	if letter == "P":
		return [[P(0, 7), P(0, 0), C(2.3, 0, 2.3, 0, 4.3, 0),
			C(2.3, 4, 4.3, 4, 2.3, 4), P(0, 4)]]
	if letter == "B":
		return [[P(0, 3.4), P(0, 0), C(2.2, 0, 2.2, 0, 4, 0),
			C(2.2, 3.4, 4, 3.4, 2.2, 3.4), P(0, 3.4), P(0, 7),
			C(2.3, 7, 2.3, 7, 4.4, 7), C(2.3, 3.4, 4.4, 3.4, 2.3, 3.4)]]
	if letter == "G":
		return [[C(4, 1, 4, 1, 3.2, -0.2), C(0, 3.5, 0, 0, 0, 7),
			C(4, 6, 3.2, 7.2, 4, 6), P(4, 3.8), P(2.4, 3.8)]]
	if letter == "S":
		return [[C(3.9, 1, 3.9, 1, 3, -0.3), C(0.1, 1.8, 0.1, -0.2, 0.1, 3.8),
			C(3.9, 5.2, 3.9, 3.2, 3.9, 7.2), C(0.1, 6, 1, 7.3, 0.1, 6)]]
	if letter == "2":
		return [[C(0.1, 1.6, 0.1, 1.6, 0.3, -0.6), C(3.9, 1.9, 3.9, -0.5, 3.9, 3.6),
			P(0, 7), P(4, 7)]]
	if letter == "7":
		return [[P(0, 0), P(4, 0), P(1.4, 7)]]
	# For the labels of scripts/generate-file-type-icons.py.
	if letter == "W":
		return [[P(-0.6, 0), P(0.7, 7), P(2, 2), P(3.3, 7), P(4.6, 0)]]
	raise SystemExit(f"no strokes for {letter}")


def label_strokes(text: str, cx: float, top: float) -> list:
	advance = 7.5
	width = advance * (len(text) - 1) + 4
	x = cx - width / 2
	strokes = []
	for letter in text:
		strokes += letter_strokes(letter, x, top)
		x += advance
	return strokes


def build_document_icon(base: bytes, colour: tuple, text: str) -> bytes:
	styles, _, shapes = split_hvif(base)
	# The flag is the last three shapes: its outline, its red fill and the
	# white letters "PDF".
	if not any(styles[shape_style(s)][:1] == b"\x02"
			and b"\xff\x6d\x6d" in styles[shape_style(s)] for s in shapes[-3:]):
		raise SystemExit("Haiku's PDF icon changed: the flag is not last")
	return labelled(base, 3, colour, text, 0)


def labelled(base: bytes, flag: int, colour: tuple, text: str,
		narrower: float | None = None) -> bytes:
	"""`base` without its last `flag` shapes, with a label at the lower right.
	A label of three letters is `narrower` than one of four."""
	styles, paths, shapes = split_hvif(base)
	shapes = shapes[:len(shapes) - flag]
	if narrower is None:
		narrower = 5.25 * (4 - len(text))
	left, width = 22.9 + narrower, 40.2 - narrower

	first_style = len(styles)
	styles += [solid(0, 0, 0, 77), solid(0, 0, 0), solid(*colour),
		solid(0xFF, 0xFF, 0xFF)]
	shadow, black, fill, white = range(first_style, first_style + 4)

	def add_path(points: list, closed: bool = True) -> int:
		paths.append(path_bytes(points, closed))
		return len(paths) - 1

	big = (0.45, 4.0)
	small = (0.0, 0.45)
	# Large: the label with the letters; a 2.2 outline is a larger shape.
	shapes.append(shape(shadow, [add_path(rounded_rect(left + 1.6, 41.3, width, 19.2,
		9.6))], big))
	shapes.append(shape(black, [add_path(rounded_rect(left, 39.9, width, 19.2,
		9.6))], big))
	shapes.append(shape(fill, [add_path(rounded_rect(left + 2.2, 42.1, width - 4.4, 14.8,
		7.4))], big))
	letters = [add_path(stroke, False) for stroke in label_strokes(text,
		left + width / 2, 46)]
	shapes.append(shape(white, letters, big, stroke=2))
	# Small: only the colour.
	shapes.append(shape(shadow, [add_path(rounded_rect(27.5, 39.3, 36.2, 24.2,
		8.1))], small))
	shapes.append(shape(black, [add_path(rounded_rect(25.9, 37.9, 36.2, 24.2,
		8.1))], small))
	shapes.append(shape(fill, [add_path(rounded_rect(28.1, 40.1, 31.8, 19.8,
		5.9))], small))
	return hvif(styles, paths, shapes)


# --- Output ------------------------------------------------------------------

def replace_block(text: str, pattern: str, block: str) -> str:
	new, count = re.subn(pattern, lambda _: block, text, count=1, flags=re.S)
	if count != 1:
		raise SystemExit(f"pattern not found: {pattern[:40]}")
	return new


def main() -> None:
	base = haiku_pdf_icon()
	icons = {}
	for name, (colour, text) in DOCUMENTS.items():
		icons[name] = build_document_icon(base, colour, text)
		target = ROOT / "distro" / "artwork" / f"writan-document-{name}.hvif"
		target.write_bytes(icons[name])
		print(f"{target.name}: {len(icons[name])} bytes")

	for name, kind in (("text/plain", "txt"), ("text/rtf", "rtf"),
			("application/vnd.oasis.opendocument.text", "odt"),
			("application/vnd.openxmlformats-officedocument."
				"wordprocessingml.document", "docx")):
		target = MIME_DIR / name
		# Haiku's ODT file has no newline at its end.
		text = target.read_text(encoding="utf-8").rstrip("\n") + "\n"
		# text/plain, ODT and DOCX have a Haiku icon; text/rtf has none.
		found = re.search(r'resource\((\d+), "META:ICON"\)', text)
		number = found.group(1) if found else "6"
		block = ("// SPDX-SnippetBegin\n"
			"// SPDX-SnippetCopyrightText: 2026 R5OS Contributors\n"
			"// SPDX-License-Identifier: MIT\n"
			"// Haiku's PDF document icon without its flag, with a "
			f"{kind.upper()} label\n"
			"// (scripts/generate-writan-icons.py).\n"
			f"resource({number}, \"META:ICON\") #'VICN' array {{\n"
			+ hvif_hex(icons[kind]) + "\n};\n// SPDX-SnippetEnd\n")
		if found:
			text = replace_block(text,
				r"(// SPDX-SnippetBegin\n(?://[^\n]*\n)*)?"
				r"resource\(\d+, \"META:ICON\"\) #'VICN' array \{.*?\};\n"
				r"(// SPDX-SnippetEnd\n)?", block)
		else:
			text = text.rstrip("\n") + "\n\n" + block
		target.write_text(text, encoding="utf-8", newline="\n")
		print(f"mime_db/{name}: icon written")


if __name__ == "__main__":
	main()
