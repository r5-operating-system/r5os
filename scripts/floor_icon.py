# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Helpers for program icons drawn on Haiku's floor axes as plain HVIF.

docs/ICONS.md, "Perspective": objects stand or lie on the floor of the
Haiku Icon Guidelines, the light comes from the upper left, a black line
of OUTLINE units runs round each part, and one flat shadow falls on the
floor straight to the right. The Patience and Doubles icons are written
with these helpers; the byte helpers (hull, grow, style and path bytes)
are those of scripts/generate-settings-icon.py.

A part is (polygon, fill): fill is ("solid", (r, g, b, a)) or
("linear", y0, y1, top colour, bottom colour), a vertical gradient. Every
part is one path and one shape; icon() writes them in order. A third value,
a whole number, is a line of that width with round corners along the polygon
in place of a filled one.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import re
import struct

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent

_spec = importlib.util.spec_from_file_location(
	"settings_icon", SCRIPTS / "generate-settings-icon.py")
_gear = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_gear)
hull = _gear.hull
grow = _gear.grow
quoted = _gear.quoted
style_bytes = _gear.style_bytes

# The floor axes, from the object's front corner: U up the left floor edge
# (two left per one up), V up the right one (one right per one up).
U = (-2 / math.sqrt(5), -1 / math.sqrt(5))
V = (1 / math.sqrt(2), -1 / math.sqrt(2))

OUTLINE = 2.0					# the black line, units, outside each part
SHADOW_ALPHA = 104				# as the Settings gear and Writan
SHADOW_REACH = 0.3				# right shift per unit of height
SHADOW_RISE = 0.14				# the floor's perspective
IDENTITY = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)
BLACK = ("solid", (0, 0, 0, 255))
SHADOW = ("solid", (0, 0, 0, SHADOW_ALPHA))


class Floor:
	"""The floor of one icon, with its front corner at `front`."""

	def __init__(self, front: tuple[float, float]):
		self.front = front

	def p(self, u: float, v: float, h: float = 0.0) -> tuple[float, float]:
		fx, fy = self.front
		return (fx + u * U[0] + v * V[0], fy + u * U[1] + v * V[1] - h)

	def face(self, points) -> list[tuple[float, float]]:
		return [self.p(*q) for q in points]

	def cast(self, points) -> list[tuple[float, float]]:
		"""Points (u, v, h) cast on the floor straight to the right, with the
		floor points under them: the hull is the shadow."""
		out = []
		for u, v, h in points:
			x, y = self.p(u, v)
			out.append((x + h * SHADOW_REACH, y - h * SHADOW_RISE))
			out.append((x, y))
		return hull(out)

	def cast_on(self, points, plane_h: float, lift: float) -> list[tuple[float, float]]:
		"""The shadow of a flat thing lying `lift` above a plane at height
		plane_h, on that plane: its corners (u, v), cast to the right."""
		out = []
		for u, v in points:
			x, y = self.p(u, v, plane_h)
			out += [(x, y), (x + lift * SHADOW_REACH, y - lift * SHADOW_RISE)]
		return hull(out)

	def box(self, u0, u1, v0, v1, h0, h1):
		"""The faces of a box the viewer sees: toward the left (v = v0),
		toward the right (u = u0) and the top."""
		return (self.face([(u0, v0, h0), (u1, v0, h0), (u1, v0, h1), (u0, v0, h1)]),
			self.face([(u0, v0, h0), (u0, v1, h0), (u0, v1, h1), (u0, v0, h1)]),
			self.face([(u0, v0, h1), (u1, v0, h1), (u1, v1, h1), (u0, v1, h1)]))

	def box_outline(self, u0, u1, v0, v1, h0, h1):
		corners = [self.p(u, v, h) for u in (u0, u1) for v in (v0, v1) for h in (h0, h1)]
		return grow(hull(corners), OUTLINE)


def linear(points, c0, c1):
	"""A vertical gradient over the polygon, c0 at its top."""
	ys = [y for _, y in points]
	return ("linear", min(ys), max(ys), c0, c1)


def solid(colour, alpha=255):
	return ("solid", tuple(colour[:3]) + (alpha,))


def clip(subject, window):
	"""The part of polygon `subject` inside the convex polygon `window`
	(Sutherland-Hodgman); both counter-clockwise or both clockwise."""
	def side(a, b, q):
		return (b[0] - a[0]) * (q[1] - a[1]) - (b[1] - a[1]) * (q[0] - a[0])

	sign = 1 if _area(window) > 0 else -1
	out = list(subject)
	for i in range(len(window)):
		a, b = window[i], window[(i + 1) % len(window)]
		inp, out = out, []
		for j in range(len(inp)):
			c, d = inp[j], inp[(j + 1) % len(inp)]
			cin, din = side(a, b, c) * sign >= 0, side(a, b, d) * sign >= 0
			if cin:
				out.append(c)
			if cin != din:
				t = side(a, b, c) / (side(a, b, c) - side(a, b, d))
				out.append((c[0] + (d[0] - c[0]) * t, c[1] + (d[1] - c[1]) * t))
		if not out:
			return []
	return out


def _area(points):
	return sum(points[i][0] * points[(i + 1) % len(points)][1]
		- points[(i + 1) % len(points)][0] * points[i][1] for i in range(len(points))) / 2


def icon(parts, on_top=()) -> bytes:
	"""The parts as HVIF; `on_top` is a list of (hvif bytes, matrix): whole
	icons drawn over the parts unchanged, only placed by the matrix
	(a, b, c, d, e, f: x' = a x + c y + e, y' = b x + d y + f)."""
	styles: list[bytes] = []
	paths: list[bytes] = []
	shapes: list[bytes] = []
	for polygon, fill, *line in parts:
		if len(polygon) < 3:
			continue
		style = _gear.style_bytes(fill)
		if style not in styles:
			styles.append(style)
		paths.append(_gear.path_bytes(polygon))
		# flag 16: one transformer, the stroke 23 (round joins and caps, miter 4)
		how = bytes([16, 1, 23, 128 + line[0], 0x22, 4]) if line else b"\x00"
		shapes.append(bytes([10, styles.index(style), 1, len(paths) - 1]) + how)
	for data, matrix in on_top:
		other = _Hvif(data)
		style_at, path_at = len(styles), len(paths)
		styles += other.styles
		paths += other.paths
		for shape in other.shapes:
			shapes.append(shape.placed(style_at, path_at, matrix))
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
	for shape in shapes:
		blob += shape
	return bytes(blob)


def subset(data: bytes, keep, count: int) -> bytes:
	"""The icon `data` with only the shapes `keep`, unchanged, and without
	what the others used. `count` is how many shapes `data` must have, so
	another icon is looked at first."""
	whole = _Hvif(data)
	if len(whole.shapes) != count:
		raise SystemExit(f"HVIF: {len(whole.shapes)} shapes, not {count}")
	shapes = [whole.shapes[i] for i in keep]
	style_at = {s: i for i, s in enumerate(sorted({shape.style for shape in shapes}))}
	path_at = {p: i for i, p in enumerate(sorted({p for shape in shapes for p in shape.paths}))}
	for shape in shapes:
		shape.style = style_at[shape.style]
		shape.paths = [path_at[p] for p in shape.paths]
	return (b"ncif" + bytes([len(style_at)]) + b"".join(whole.styles[s] for s in style_at)
		+ bytes([len(path_at)]) + b"".join(whole.paths[p] for p in path_at)
		+ bytes([len(shapes)]) + b"".join(shape.placed(0, 0, IDENTITY) for shape in shapes))


def scaled(factor: float, x: float, y: float):
	"""The matrix for icon(on_top): `factor` times the size, moved to x, y."""
	return (factor, 0.0, 0.0, factor, x, y)


def float24(value: float) -> bytes:
	"""HVIF's 24-bit float: sign, 6 bits of exponent (bias 32), 17 of
	mantissa."""
	if value == 0.0:
		return b"\x00\x00\x00"
	bits = struct.unpack("<I", struct.pack("<f", value))[0]
	exponent = ((bits >> 23) & 0xFF) - 127
	if not -32 <= exponent < 32:
		raise SystemExit(f"float24: {value} out of range")
	short = ((bits >> 31) << 23) | ((exponent + 32) << 17) | ((bits & 0x7FFFFF) >> 6)
	return bytes([(short >> 16) & 0xFF, (short >> 8) & 0xFF, short & 0xFF])


def _float24_value(b: bytes) -> float:
	short = (b[0] << 16) | (b[1] << 8) | b[2]
	if short == 0:
		return 0.0
	bits = ((short >> 23) << 31) | ((((short >> 17) & 0x3F) - 32 + 127) << 23) | ((short & 0x1FFFF) << 6)
	return struct.unpack("<f", struct.pack("<I", bits))[0]


def _multiply(first, second):
	"""first, then second."""
	a1, b1, c1, d1, e1, f1 = first
	a2, b2, c2, d2, e2, f2 = second
	return (a1 * a2 + b1 * c2, a1 * b2 + b1 * d2, c1 * a2 + d1 * c2,
		c1 * b2 + d1 * d2, e1 * a2 + f1 * c2 + e2, e1 * b2 + f1 * d2 + f2)


class _Shape:
	def __init__(self, style, paths, flags, matrix, rest):
		self.style, self.paths, self.flags = style, paths, flags
		self.matrix, self.rest = matrix, rest

	def placed(self, style_at, path_at, place) -> bytes:
		"""This shape with its styles and paths moved, its own matrix (and
		translation) followed by `place`; its LOD and transformers kept."""
		matrix = _multiply(self.matrix, place)
		flags = (self.flags | 2) & ~32
		return (bytes([10, self.style + style_at, len(self.paths)])
			+ bytes(p + path_at for p in self.paths) + bytes([flags])
			+ b"".join(float24(v) for v in matrix) + self.rest)


class _Hvif:
	"""The raw styles and paths of an HVIF, and its shapes parsed."""

	def __init__(self, data: bytes):
		if data[:4] != b"ncif":
			raise SystemExit("not HVIF")
		self.data, self.at = data, 4
		self.styles = [self._style() for _ in range(self._u8())]
		self.paths = [self._path() for _ in range(self._u8())]
		self.shapes = [self._shape() for _ in range(self._u8())]
		if self.at != len(data):
			raise SystemExit("HVIF: bytes after the shapes")

	def _u8(self):
		self.at += 1
		return self.data[self.at - 1]

	def _coord(self):
		v = self._u8()
		if v & 128:
			w = self._u8()
			return (((v & 127) << 8) | w) / 102.0 - 128.0
		return v - 32.0

	def _style(self) -> bytes:
		start = self.at
		kind = self._u8()
		if kind in (1, 3, 4, 5):
			self.at += {1: 4, 3: 3, 4: 2, 5: 1}[kind]
		elif kind == 2:
			self.at += 1
			flags = self._u8()
			count = self._u8()
			if flags & 2:
				self.at += 18
			per = (1 if flags & 4 else 2) if flags & 16 else (3 if flags & 4 else 4)
			self.at += count * (1 + per)
		else:
			raise SystemExit(f"HVIF: style type {kind}")
		return self.data[start:self.at]

	def _path(self) -> bytes:
		start = self.at
		flags = self._u8()
		count = self._u8()
		if flags & 8:
			for _ in range(2 * count):
				self._coord()
		elif flags & 4:
			commands = self.data[self.at:self.at + (count + 3) // 4]
			self.at += (count + 3) // 4
			for i in range(count):
				for _ in range((1, 1, 2, 6)[(commands[i // 4] >> (2 * (i % 4))) & 3]):
					self._coord()
		else:
			for _ in range(6 * count):
				self._coord()
		return self.data[start:self.at]

	def _shape(self) -> _Shape:
		if self._u8() != 10:
			raise SystemExit("HVIF: shape type")
		style = self._u8()
		paths = [self._u8() for _ in range(self._u8())]
		flags = self._u8()
		matrix = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)
		if flags & 2:
			matrix = tuple(_float24_value(self.data[self.at + 3 * i:self.at + 3 * i + 3]) for i in range(6))
			self.at += 18
		if flags & 32:
			x, y = self._coord(), self._coord()
			matrix = _multiply(matrix, (1, 0, 0, 1, x, y))
		start = self.at
		if flags & 8:
			self.at += 2
		if flags & 16:
			for _ in range(self._u8()):
				kind = self._u8()
				self.at += {20: 18, 22: 27, 21: 3, 23: 3}[kind]
		return _Shape(style, paths, flags, matrix, self.data[start:self.at])


def restroked(data: bytes, widths: dict[int, int], left_out=()) -> bytes:
	"""The icon `data` with other line widths: `widths` maps a shape's number
	to its new width, before the icon is scaled. The shapes `left_out` are not
	in the result, nor the styles and paths only they used."""
	whole = _Hvif(data)
	for i, width in widths.items():
		shape = whole.shapes[i]
		at = 2 if shape.flags & 8 else 0	# behind the level of detail
		if not shape.flags & 16 or shape.rest[at:at + 2] != b"\x01\x17":
			raise SystemExit(f"HVIF: shape {i} is not a plain stroke")
		rest = bytearray(shape.rest)
		rest[at + 2] = width + 128
		shape.rest = bytes(rest)
	shapes = [s for i, s in enumerate(whole.shapes) if i not in left_out]
	styles = sorted({s.style for s in shapes})
	paths = sorted({p for s in shapes for p in s.paths})
	for shape in shapes:
		shape.style = styles.index(shape.style)
		shape.paths = [paths.index(p) for p in shape.paths]
	return (b"ncif" + bytes([len(styles)]) + b"".join(whole.styles[s] for s in styles)
		+ bytes([len(paths)]) + b"".join(whole.paths[p] for p in paths) + bytes([len(shapes)])
		+ b"".join(s.placed(0, 0, (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)) for s in shapes))


def replace_icon(text: str, block: str, where: str) -> str:
	"""`text` (an rdef) with its vector_icon and the comment lines above it
	replaced by `block`."""
	new, count = re.subn(
		r"(?:^// SPDX-SnippetBegin\n)?(?:^//[^\n]*\n)*^resource vector_icon \{.*?^\};\n"
		r"(?:^// SPDX-SnippetEnd\n)?", lambda _: block, text, count=1, flags=re.S | re.M)
	if count != 1:
		raise SystemExit(f"{where}: no vector_icon found")
	return new


# --- Glyph outlines from a TrueType font ----------------------------------------

class Font:
	"""The outlines of a TrueType font's simple glyphs, as polygons in font
	units (y up): only what an icon's numbers need."""

	def __init__(self, path: pathlib.Path):
		self.data = path.read_bytes()
		count = struct.unpack(">H", self.data[4:6])[0]
		self.tables = {}
		for i in range(count):
			tag, _, offset, length = struct.unpack(">4sIII", self.data[12 + 16 * i:28 + 16 * i])
			self.tables[tag.decode()] = (offset, length)
		head = self.tables["head"][0]
		self.units = struct.unpack(">H", self.data[head + 18:head + 20])[0]
		self.long_loca = struct.unpack(">h", self.data[head + 50:head + 52])[0] == 1
		self.cmap = self._cmap()

	def _cmap(self) -> dict[int, int]:
		base = self.tables["cmap"][0]
		count = struct.unpack(">H", self.data[base + 2:base + 4])[0]
		for i in range(count):
			platform, encoding, offset = struct.unpack(">HHI", self.data[base + 4 + 8 * i:base + 12 + 8 * i])
			at = base + offset
			if struct.unpack(">H", self.data[at:at + 2])[0] == 4 and platform in (0, 3):
				segs = struct.unpack(">H", self.data[at + 6:at + 8])[0] // 2
				ends = struct.unpack(f">{segs}H", self.data[at + 14:at + 14 + 2 * segs])
				starts_at = at + 16 + 2 * segs
				starts = struct.unpack(f">{segs}H", self.data[starts_at:starts_at + 2 * segs])
				deltas = struct.unpack(f">{segs}h", self.data[starts_at + 2 * segs:starts_at + 4 * segs])
				ranges_at = starts_at + 4 * segs
				ranges = struct.unpack(f">{segs}H", self.data[ranges_at:ranges_at + 2 * segs])
				table = {}
				for s in range(segs):
					for c in range(starts[s], min(ends[s], 0x7F) + 1):
						if ranges[s] == 0:
							table[c] = (c + deltas[s]) & 0xFFFF
						else:
							g_at = ranges_at + 2 * s + ranges[s] + 2 * (c - starts[s])
							g = struct.unpack(">H", self.data[g_at:g_at + 2])[0]
							table[c] = (g + deltas[s]) & 0xFFFF if g else 0
				return table
		raise SystemExit("font: no cmap of format 4")

	def _glyph(self, index: int) -> bytes:
		loca = self.tables["loca"][0]
		if self.long_loca:
			a, b = struct.unpack(">II", self.data[loca + 4 * index:loca + 4 * index + 8])
		else:
			a, b = (2 * x for x in struct.unpack(">HH", self.data[loca + 2 * index:loca + 2 * index + 4]))
		glyf = self.tables["glyf"][0]
		return self.data[glyf + a:glyf + b]

	def contours(self, char: str, steps: int = 4) -> list[list[tuple[float, float]]]:
		"""The glyph of `char` as closed polygons, its quadratic curves cut
		in `steps` straight pieces."""
		g = self._glyph(self.cmap[ord(char)])
		n = struct.unpack(">h", g[0:2])[0]
		if n < 0:
			raise SystemExit(f"font: {char!r} is a composite glyph")
		ends = struct.unpack(f">{n}H", g[10:10 + 2 * n])
		total = ends[-1] + 1
		at = 10 + 2 * n
		at += 2 + struct.unpack(">H", g[at:at + 2])[0]
		flags = []
		while len(flags) < total:
			f = g[at]
			at += 1
			flags.append(f)
			if f & 8:
				flags += [f] * g[at]
				at += 1
		flags = flags[:total]

		def read(short, same):
			nonlocal at
			out, value = [], 0
			for f in flags:
				if f & short:
					d = g[at]
					at += 1
					value += d if f & same else -d
				elif not f & same:
					value += struct.unpack(">h", g[at:at + 2])[0]
					at += 2
				out.append(value)
			return out

		xs = read(2, 16)
		ys = read(4, 32)
		result, start = [], 0
		for end in ends:
			pts = [(xs[i], ys[i], bool(flags[i] & 1)) for i in range(start, end + 1)]
			start = end + 1
			result.append(_flatten(pts, steps))
		return result

	def advance_box(self, char: str):
		g = self._glyph(self.cmap[ord(char)])
		return struct.unpack(">4h", g[2:10])			# xmin, ymin, xmax, ymax


def _flatten(points, steps):
	# make every off-curve pair have an on-curve point between them
	pts = []
	for i, (x, y, on) in enumerate(points):
		nx, ny, non = points[(i + 1) % len(points)]
		pts.append((x, y, on))
		if not on and not non:
			pts.append(((x + nx) / 2, (y + ny) / 2, True))
	first = next(i for i, q in enumerate(pts) if q[2])
	pts = pts[first:] + pts[:first]
	out = []
	i = 0
	while i < len(pts):
		x, y, on = pts[i]
		nxt = pts[(i + 1) % len(pts)]
		if nxt[2]:
			out.append((x, y))
			i += 1
		else:
			end = pts[(i + 2) % len(pts)]
			for k in range(steps):
				t = k / steps
				out.append(((1 - t) ** 2 * x + 2 * (1 - t) * t * nxt[0] + t * t * end[0],
					(1 - t) ** 2 * y + 2 * (1 - t) * t * nxt[1] + t * t * end[1]))
			i += 2
	return out


def area(points) -> float:
	"""Signed area: TrueType outer contours are clockwise in y-up units, so
	negative here; holes positive."""
	return _area(points)
