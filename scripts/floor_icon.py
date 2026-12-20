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
part is one path and one shape; icon() writes them in order.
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

# The floor axes, from the object's front corner: U up the left floor edge
# (two left per one up), V up the right one (one right per one up).
U = (-2 / math.sqrt(5), -1 / math.sqrt(5))
V = (1 / math.sqrt(2), -1 / math.sqrt(2))

OUTLINE = 2.0					# the black line, units, outside each part
SHADOW_ALPHA = 104				# as the Settings gear and Writan
SHADOW_REACH = 0.3				# right shift per unit of height
SHADOW_RISE = 0.14				# the floor's perspective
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


def icon(parts) -> bytes:
	styles: list[bytes] = []
	paths: list[bytes] = []
	shapes: list[tuple[int, int]] = []
	for polygon, fill in parts:
		if len(polygon) < 3:
			continue
		style = _gear.style_bytes(fill)
		if style not in styles:
			styles.append(style)
		paths.append(_gear.path_bytes(polygon))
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
