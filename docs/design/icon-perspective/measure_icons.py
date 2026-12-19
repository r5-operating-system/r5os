# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Research tool for docs/design/ICON-PERSPECTIVE.md (19 Dec 2026).

Reads HVIF icons from rdef and .hvif files, renders them with Pillow (an
approximation of Haiku's IconRenderer: even-odd fill, no hinting), and
measures what the Haiku Icon Guidelines describe: the slope of straight
edges, the direction of the light in linear gradients, the dark outline
around the silhouette, the direction of the cast shadow and pure RGB colours.

This is a dry run on Windows (Python 3 + Pillow); it is not part of the build
and not a policy check. Usage:

	py docs/design/icon-perspective/measure_icons.py measure
	py docs/design/icon-perspective/measure_icons.py render
"""

import math
import pathlib
import re
import struct
import subprocess
import sys

from PIL import Image, ImageChops, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT = pathlib.Path(__file__).resolve().parent


# --- sources -----------------------------------------------------------------

def read_source(path):
	"""The file's bytes; from git (HEAD) when the working tree does not have
	it, as in a sparse checkout without haiku/."""
	if path.exists():
		return path.read_bytes()
	relative = path.resolve().relative_to(ROOT).as_posix()
	return subprocess.run(["git", "-C", str(ROOT), "show", f"HEAD:{relative}"],
		capture_output=True, check=True).stdout


def rdef_resources(path):
	"""(name, type, bytes) for every hex array resource in an rdef file."""
	text = read_source(path).decode("utf-8", errors="replace")
	found = []
	pattern = re.compile(
		r"resource\s*(?:\(([^)]*)\))?\s*(?:#'(\w{4})'\s*)?(vector_icon|large_icon|"
		r"mini_icon|array)?\s*(?:array)?\s*\{(.*?)\}\s*;", re.S)
	for match in pattern.finditer(text):
		ident, kind, word, body = match.groups()
		chunks = re.findall(r'\$"([0-9A-Fa-f]*)"', body)
		if not chunks:
			continue
		data = bytes.fromhex("".join(chunks))
		if word == "vector_icon":
			kind = "VICN"
		elif word == "large_icon":
			kind = "ICON"
		elif word == "mini_icon":
			kind = "MICN"
		found.append(((ident or word or "").strip(), kind, data))
	return found


def vector_icons(path):
	if path.suffix == ".hvif":
		return [(path.stem, read_source(path))]
	return [(ident, data) for ident, kind, data in rdef_resources(path)
		if data[:4] == b"ncif"]


# --- HVIF --------------------------------------------------------------------

def float24(data):
	value = (data[0] << 16) | (data[1] << 8) | data[2]
	if value == 0:
		return 0.0
	sign = (value >> 23) & 1
	exponent = (value >> 17) & 63
	mantissa = value & 0x1FFFF
	bits = (sign << 31) | ((exponent - 32 + 127) << 23) | (mantissa << 6)
	return struct.unpack(">f", struct.pack(">I", bits))[0]


class Reader:
	def __init__(self, data):
		self.data = data
		self.at = 0

	def u8(self):
		value = self.data[self.at]
		self.at += 1
		return value

	def take(self, count):
		value = self.data[self.at:self.at + count]
		if len(value) != count:
			raise ValueError("HVIF ended early")
		self.at += count
		return value

	def coord(self):
		value = self.u8()
		if value & 128:
			return (((value & 127) << 8) | self.u8()) / 102.0 - 128.0
		return value - 32.0

	def point(self):
		return (self.coord(), self.coord())

	def matrix(self, count):
		return [float24(self.take(3)) for _ in range(count)]


IDENTITY = [1.0, 0.0, 0.0, 1.0, 0.0, 0.0]


def multiply(first, second):
	"""first, then second; x' = a x + c y + e, y' = b x + d y + f."""
	a1, b1, c1, d1, e1, f1 = first
	a2, b2, c2, d2, e2, f2 = second
	return [a1 * a2 + b1 * c2, a1 * b2 + b1 * d2, c1 * a2 + d1 * c2,
		c1 * b2 + d1 * d2, e1 * a2 + f1 * c2 + e2, e1 * b2 + f1 * d2 + f2]


def apply(m, p):
	return (m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5])


def invert(m):
	a, b, c, d, e, f = m
	det = a * d - b * c
	if abs(det) < 1e-12:
		return None
	return [d / det, -b / det, -c / det, a / det,
		(c * f - d * e) / det, (b * e - a * f) / det]


def parse(data):
	r = Reader(data)
	if r.take(4) != b"ncif":
		raise ValueError("not HVIF")
	styles = []
	for _ in range(r.u8()):
		kind = r.u8()
		if kind == 1:
			styles.append({"stops": [(0, tuple(r.take(4)))]})
		elif kind == 3:
			styles.append({"stops": [(0, tuple(r.take(3)) + (255,))]})
		elif kind == 4:
			g, a = r.take(2)
			styles.append({"stops": [(0, (g, g, g, a))]})
		elif kind == 5:
			g = r.u8()
			styles.append({"stops": [(0, (g, g, g, 255))]})
		elif kind == 2:
			gtype = r.u8()
			flags = r.u8()
			count = r.u8()
			matrix = r.matrix(6) if flags & 2 else list(IDENTITY)
			stops = []
			for _ in range(count):
				offset = r.u8()
				if flags & 16:
					g = r.u8()
					a = 255 if flags & 4 else r.u8()
					colour = (g, g, g, a)
				else:
					colour = tuple(r.take(3 if flags & 4 else 4))
					if flags & 4:
						colour += (255,)
				stops.append((offset, colour))
			styles.append({"gradient": gtype, "matrix": matrix, "stops": stops})
		else:
			raise ValueError(f"style type {kind}")
	paths = []
	for _ in range(r.u8()):
		flags = r.u8()
		count = r.u8()
		points = []	# (point, in, out)
		if flags & 8:
			for _ in range(count):
				p = r.point()
				points.append((p, p, p))
		elif flags & 4:
			commands = r.take((count + 3) // 4)
			x = y = 0.0
			for index in range(count):
				command = (commands[index // 4] >> ((index % 4) * 2)) & 3
				if command == 0:
					x = r.coord()
					p = (x, y)
					points.append((p, p, p))
				elif command == 1:
					y = r.coord()
					p = (x, y)
					points.append((p, p, p))
				elif command == 2:
					x, y = r.point()
					p = (x, y)
					points.append((p, p, p))
				else:
					p = r.point()
					pin = r.point()
					pout = r.point()
					x, y = p
					points.append((p, pin, pout))
		else:
			for _ in range(count):
				points.append((r.point(), r.point(), r.point()))
		paths.append({"closed": bool(flags & 2), "points": points})
	shapes = []
	for _ in range(r.u8()):
		if r.u8() != 10:
			raise ValueError("shape type")
		style = r.u8()
		shape_paths = [r.u8() for _ in range(r.u8())]
		flags = r.u8()
		matrix = list(IDENTITY)
		if flags & 2:
			matrix = r.matrix(6)
		if flags & 32:
			matrix = multiply(matrix, [1, 0, 0, 1, r.coord(), r.coord()])
		lod = (0.0, 4.0)
		if flags & 8:
			lod = (r.u8() / 63.75, r.u8() / 63.75)
		transformers = []
		if flags & 16:
			for _ in range(r.u8()):
				kind = r.u8()
				if kind == 20:
					transformers.append(("affine", r.matrix(6)))
				elif kind == 22:
					transformers.append(("perspective", r.matrix(9)))
				elif kind == 21:
					w, join, miter = r.take(3)
					transformers.append(("contour", w - 128.0))
				elif kind == 23:
					w, options, miter = r.take(3)
					transformers.append(("stroke", w - 128.0, options & 15,
						options >> 4))
				else:
					raise ValueError(f"transformer {kind}")
		shapes.append({"style": style, "paths": shape_paths, "matrix": matrix,
			"lod": lod, "transformers": transformers, "hinting": bool(flags & 4)})
	return {"styles": styles, "paths": paths, "shapes": shapes}


def bezier(p0, c0, c1, p1, steps):
	out = []
	for i in range(1, steps + 1):
		t = i / steps
		u = 1 - t
		out.append((u * u * u * p0[0] + 3 * u * u * t * c0[0] + 3 * u * t * t * c1[0]
			+ t * t * t * p1[0], u * u * u * p0[1] + 3 * u * u * t * c0[1]
			+ 3 * u * t * t * c1[1] + t * t * t * p1[1]))
	return out


def is_straight(p0, c0, c1, p1):
	return (math.dist(p0, c0) < 0.35 and math.dist(p1, c1) < 0.35)


def segments(path):
	"""(p0, c0, c1, p1) for every segment, closing segment included."""
	pts = path["points"]
	out = []
	n = len(pts)
	last = n if path["closed"] else n - 1
	for i in range(last):
		a = pts[i]
		b = pts[(i + 1) % n]
		out.append((a[0], a[2], b[1], b[0]))
	return out


def shape_transform(shape):
	"""The affine part a point goes through (transformers, then the shape),
	and an optional perspective (applied before the shape matrix)."""
	m = list(IDENTITY)
	persp = None
	for t in shape["transformers"]:
		if t[0] == "affine":
			m = multiply(m, t[1])
		elif t[0] == "perspective":
			persp = t[1]
	return m, persp, shape["matrix"]


def transform_point(p, shape):
	m, persp, sm = shape_transform(shape)
	p = apply(m, p)
	if persp:
		sx, shy, w0, shx, sy, w1, tx, ty, w2 = persp
		d = w0 * p[0] + w1 * p[1] + w2
		if abs(d) > 1e-9:
			p = ((sx * p[0] + shx * p[1] + tx) / d, (shy * p[0] + sy * p[1] + ty) / d)
	return apply(sm, p)


def shape_polygons(icon, shape, steps=8):
	polys = []
	for index in shape["paths"]:
		if index >= len(icon["paths"]):
			continue
		path = icon["paths"][index]
		pts = path["points"]
		if not pts:
			continue
		poly = [pts[0][0]]
		for p0, c0, c1, p1 in segments(path):
			if is_straight(p0, c0, c1, p1):
				poly.append(p1)
			else:
				poly.extend(bezier(p0, c0, c1, p1, steps))
		polys.append(([transform_point(p, shape) for p in poly], path["closed"]))
	return polys


# --- rendering ---------------------------------------------------------------

SS = 4
_ramps = {}


def ramp(kind):
	"""A gradient field in gradient space: 'L' image and its mapping."""
	if kind in _ramps:
		return _ramps[kind]
	if kind == 0:
		img = Image.new("L", (2048, 8))
		img.putdata([max(0, min(255, int((x - 1024 + 64) / 128 * 255)))
			for x in range(2048)] * 8)
		res = (img, 1024.0, 1.0)
	else:
		size = 512
		data = []
		for y in range(size):
			gy = (y - 256) / 2.0
			for x in range(size):
				gx = (x - 256) / 2.0
				if kind == 1:
					t = math.hypot(gx, gy) / 64
				elif kind == 2:
					t = max(abs(gx), abs(gy)) / 64
				elif kind == 3:
					t = (math.atan2(gy, gx) % (2 * math.pi)) / (2 * math.pi)
				elif kind == 4:
					t = abs(gx * gy) / 64 / 64
				else:
					t = math.sqrt(abs(gx * gy)) / 64
				data.append(max(0, min(255, int(t * 255))))
		img = Image.new("L", (size, size))
		img.putdata(data)
		res = (img, 256.0, 2.0)
	_ramps[kind] = res
	return res


def stop_luts(stops):
	stops = sorted(stops)
	luts = [[], [], [], []]
	for v in range(256):
		if v <= stops[0][0]:
			c = stops[0][1]
		elif v >= stops[-1][0]:
			c = stops[-1][1]
		else:
			for (o0, c0), (o1, c1) in zip(stops, stops[1:]):
				if o0 <= v <= o1:
					t = (v - o0) / max(1, o1 - o0)
					c = tuple(c0[i] + (c1[i] - c0[i]) * t for i in range(4))
					break
		for i in range(4):
			luts[i].append(int(round(c[i])))
	return luts


def style_fill(style, shape, size):
	w = size * SS
	stops = style["stops"]
	if "gradient" not in style:
		return Image.new("RGBA", (w, w), stops[0][1])
	img, centre, scale = ramp(style["gradient"])
	m, persp, sm = shape_transform(shape)
	total = multiply(multiply(style["matrix"], m), sm)
	total = multiply(total, [w / 64.0, 0, 0, w / 64.0, 0, 0])
	inv = invert(total)
	if inv is None:
		return Image.new("RGBA", (w, w), stops[0][1])
	a, b, c, d, e, f = inv
	# output pixel (x, y) -> gradient (gx, gy) -> ramp pixel
	if style["gradient"] == 0:
		coeffs = (a * scale, c * scale, e * scale + centre, 0, 0, 4)
	else:
		coeffs = (a * scale, c * scale, e * scale + centre,
			b * scale, d * scale, f * scale + centre)
	field = img.transform((w, w), Image.AFFINE, coeffs, Image.BILINEAR,
		fillcolor=255)
	luts = stop_luts(stops)
	return Image.merge("RGBA", [field.point(l) for l in luts])


def shape_mask(icon, shape, size):
	w = size * SS
	k = w / 64.0
	mask = Image.new("L", (w, w), 0)
	stroke = [t for t in shape["transformers"] if t[0] == "stroke"]
	contour = [t for t in shape["transformers"] if t[0] == "contour"]
	for poly, closed in shape_polygons(icon, shape):
		pts = [(x * k, y * k) for x, y in poly]
		if len(pts) < 2:
			continue
		layer = Image.new("L", (w, w), 0)
		draw = ImageDraw.Draw(layer)
		if stroke:
			width = max(1, int(round(stroke[0][1] * k * _scale(shape))))
			draw.line(pts + ([pts[0]] if closed else []), fill=255, width=width,
				joint="curve")
			mask = ImageChops.lighter(mask, layer)
			continue
		if len(pts) >= 3:
			draw.polygon(pts, fill=255)
		if contour:
			width = int(round(abs(contour[0][1]) * 2 * k))
			if width > 0:
				draw.line(pts + [pts[0]], fill=255 if contour[0][1] > 0 else 0,
					width=width, joint="curve")
		mask = ImageChops.logical_xor(mask.convert("1"), layer.convert("1")).convert("L")
	return mask


def _scale(shape):
	m = shape["matrix"]
	return math.sqrt(abs(m[0] * m[3] - m[1] * m[2])) or 1.0


def render(icon, size):
	w = size * SS
	canvas = Image.new("RGBA", (w, w), (0, 0, 0, 0))
	scale = size / 64.0
	for shape in icon["shapes"]:
		lo, hi = shape["lod"]
		if not (lo <= scale < hi or (hi >= 3.99 and scale >= lo)):
			continue
		if shape["style"] >= len(icon["styles"]):
			continue
		fill = style_fill(icon["styles"][shape["style"]], shape, size)
		mask = shape_mask(icon, shape, size)
		alpha = ImageChops.multiply(fill.getchannel("A"), mask)
		fill.putalpha(alpha)
		canvas = Image.alpha_composite(canvas, fill)
	return canvas.resize((size, size), Image.BOX)


def cmap8(data, side):
	palette = []
	text = read_source(ROOT / "haiku/headers/private/interface/Palette.h").decode()
	for r, g, b, a in re.findall(r"\{\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+)\s*\}", text):
		palette.append((int(r), int(g), int(b), 255))
	img = Image.new("RGBA", (side, side))
	img.putdata([(0, 0, 0, 0) if v == 255 else palette[v] for v in data[:side * side]])
	return img


# --- measuring ---------------------------------------------------------------

def luma(c):
	return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]


def edge_angles(icon):
	"""(angle in degrees, length) of every straight edge of 4 units or
	longer; screen axes, so +26.6 is 'one down per two right'."""
	out = []
	for shape in icon["shapes"]:
		if shape["lod"][0] > 0.5:
			continue
		if any(t[0] == "stroke" for t in shape["transformers"]):
			pass
		for index in shape["paths"]:
			if index >= len(icon["paths"]):
				continue
			for p0, c0, c1, p1 in segments(icon["paths"][index]):
				if not is_straight(p0, c0, c1, p1):
					continue
				a = transform_point(p0, shape)
				b = transform_point(p1, shape)
				length = math.dist(a, b)
				if length < 4:
					continue
				angle = math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))
				while angle <= -90:
					angle += 180
				while angle > 90:
					angle -= 180
				out.append((angle, length))
	return out


def light_directions(icon):
	"""Direction (degrees, screen axes: 0 right, 90 down) towards which each
	linear gradient gets lighter; that is where its light comes from."""
	out = []
	for shape in icon["shapes"]:
		style = icon["styles"][shape["style"]] if shape["style"] < len(icon["styles"]) else None
		if not style or style.get("gradient") != 0:
			continue
		stops = sorted(style["stops"])
		first, last = stops[0][1], stops[-1][1]
		if min(first[3], last[3]) < 128:
			continue
		diff = luma(last) - luma(first)
		if abs(diff) < 24:
			continue
		m, persp, sm = shape_transform(shape)
		total = multiply(multiply(style["matrix"], m), sm)
		dx, dy = total[0], total[1]
		if diff < 0:
			dx, dy = -dx, -dy
		out.append(math.degrees(math.atan2(dy, dx)))
	return out


def shadow_direction(icon):
	"""Centre of the cast-shadow shapes (dark, partly transparent) against
	the centre of the opaque shapes, in icon units; None without a shadow."""
	shadow = []
	body = []
	for shape in icon["shapes"]:
		if shape["style"] >= len(icon["styles"]):
			continue
		stops = icon["styles"][shape["style"]]["stops"]
		alphas = [c[3] for _, c in stops]
		lumas = [luma(c) for _, c in stops]
		pts = [p for poly, closed in shape_polygons(icon, shape, 4) for p in poly]
		if not pts:
			continue
		if max(alphas) <= 200 and max(lumas) <= 90 and min(alphas) < 200:
			shadow.extend(pts)
		elif min(alphas) >= 230:
			body.extend(pts)
	if not shadow or not body:
		return None
	# How far the shadow reaches past the body on the left and on the right,
	# and past its bottom, in icon units (64 units = the icon).
	left = min(p[0] for p in body) - min(p[0] for p in shadow)
	right = max(p[0] for p in shadow) - max(p[0] for p in body)
	below = max(p[1] for p in shadow) - max(p[1] for p in body)
	return (left, right, below)


def outline_share(image):
	"""Share of the silhouette's edge pixels that are dark (luma < 80)."""
	w, h = image.size
	px = image.load()
	edge = dark = 0
	for y in range(h):
		for x in range(w):
			r, g, b, a = px[x, y]
			if a < 160:
				continue
			border = False
			for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
				nx, ny = x + dx, y + dy
				if nx < 0 or ny < 0 or nx >= w or ny >= h or px[nx, ny][3] < 60:
					border = True
					break
			if border:
				edge += 1
				if luma((r, g, b)) < 80:
					dark += 1
	return dark / edge if edge else 0.0


def pure_colours(icon):
	n = 0
	for style in icon["styles"]:
		for _, c in style["stops"]:
			ch = sorted(c[:3])
			if ch[2] == 255 and ch[1] == 0 and ch[0] == 0:
				n += 1
	return n


def classify(angle):
	for name, target in (("1:2 down (+26.6)", 26.57), ("1:1 up (-45)", -45.0),
			("1:2 up (-26.6)", -26.57), ("1:1 down (+45)", 45.0)):
		if abs(angle - target) <= 4.0:
			return name
	if abs(angle) <= 3:
		return "horizontal"
	if abs(abs(angle) - 90) <= 3:
		return "vertical"
	return "other"


def compass(deg):
	names = ["right", "lower right", "down", "lower left", "left", "upper left",
		"up", "upper right"]
	return names[int(((deg % 360) + 22.5) // 45) % 8]


# --- the sample --------------------------------------------------------------

HAIKU_SAMPLE = [
	("Tracker: app", "haiku/src/kits/tracker/TrackerIcons.rdef", "R_AppIcon"),
	("Tracker: file", "haiku/src/kits/tracker/TrackerIcons.rdef", "R_FileIcon"),
	("Tracker: folder", "haiku/src/kits/tracker/TrackerIcons.rdef", "R_BeosFolderIcon"),
	("Tracker: prefs folder", "haiku/src/kits/tracker/TrackerIcons.rdef", "R_PrefsDirIcon"),
	("Tracker: home", "haiku/src/kits/tracker/TrackerIcons.rdef", "R_HomeDirIcon"),
	("Tracker: trash", "haiku/src/kits/tracker/TrackerIcons.rdef", "R_TrashIcon"),
	("Tracker: query", "haiku/src/kits/tracker/TrackerIcons.rdef", "2, \"BEOS:L:application/x-vnd.Be-query\""),
	("Tracker: volume", "haiku/src/kits/tracker/TrackerIcons.rdef", "3, \"BEOS:L:application/x-vnd.Be-volume\""),
	("Tracker: printer", "haiku/src/kits/tracker/TrackerIcons.rdef", "R_PrinterIcon"),
	("Terminal", "haiku/src/apps/terminal/Terminal.rdef", None),
	("Mail", "haiku/src/apps/mail/Mail.rdef", None),
	("Expander", "haiku/src/apps/expander/Expander.rdef", None),
	("DiskProbe", "haiku/src/apps/diskprobe/DiskProbe.rdef", None),
	("DriveSetup", "haiku/src/apps/drivesetup/DriveSetup.rdef", None),
	("Installer", "haiku/src/apps/installer/Installer.rdef", None),
	("Magnify", "haiku/src/apps/magnify/Magnify.rdef", None),
	("MediaPlayer", "haiku/src/apps/mediaplayer/MediaPlayer.rdef", None),
	("Icon-O-Matic", "haiku/src/apps/icon-o-matic/Icon-O-Matic.rdef", None),
	("HaikuDepot", "haiku/src/apps/haikudepot/HaikuDepot.rdef", None),
	("DeskCalc", "haiku/src/apps/deskcalc/DeskCalc.rdef", None),
	("Devices", "haiku/src/apps/devices/Devices.rdef", None),
	("ActivityMonitor", "haiku/src/apps/activitymonitor/ActivityMonitor.rdef", None),
	("CharacterMap", "haiku/src/apps/charactermap/CharacterMap.rdef", None),
	("Pairs", "haiku/src/apps/pairs/Pairs.rdef", None),
	("StyledEdit", "haiku/src/apps/stylededit/StyledEdit.rdef", None),
	("ShowImage", "haiku/src/apps/showimage/ShowImage.rdef", None),
	("People", "haiku/src/apps/people/People.rdef", None),
	("Screenshot", "haiku/src/apps/screenshot/Screenshot.rdef", None),
	("Workspaces", "haiku/src/apps/workspaces/Workspaces.rdef", None),
]

R5_SAMPLE = [
	("Settings (pebble + wrench)", "distro/settings/Settings.rdef", "0, \"BEOS:ICON\""),
	("Pebble", "distro/artwork/r5-symbol.hvif", None),
	("Writan", "distro/artwork/writan-icon.hvif", None),
	("Sendan", "distro/artwork/sendan-icon.hvif", None),
	("Writan DOCX document", "distro/artwork/writan-document-docx.hvif", None),
	("Aomi", "distro/artwork/aomi-icon.hvif", None),
	("Doubles", "distro/apps/doubles/Doubles.rdef", None),
	("Memory", "distro/apps/memory/Memory.rdef", None),
	("Patience", "distro/apps/patience/Patience.rdef", None),
	("Device Manager", "distro/apps/devicemanager/DeviceManager.rdef", None),
	("Wi-Fi", "distro/wifi/app/WiFi.rdef", None),
	("MIDI Monitor", "distro/apps/midimonitor/MidiMonitor.rdef", None),
]

BEOS_SAMPLE = [
	("BeOS: query", "2, \"BEOS:L:application/x-vnd.Be-query\""),
	("BeOS: volume", "3, \"BEOS:L:application/x-vnd.Be-volume\""),
	("BeOS: query template", "4, \"BEOS:L:application/x-vnd.be-querytemplate\""),
	("BeOS: symlink", "6, \"BEOS:L:application/x-vnd.be-symlink\""),
]


def load(path, ident):
	full = pathlib.Path(path) if pathlib.Path(path).is_absolute() else ROOT / path
	try:
		read_source(full)
	except (subprocess.CalledProcessError, ValueError):
		return None
	icons = vector_icons(full)
	if not icons:
		return None
	if ident is None:
		for name, data in icons:
			if name in ("vector_icon", "0, \"BEOS:ICON\"") or "BEOS:ICON" in name:
				return data
		return icons[0][1]
	for name, data in icons:
		if name == ident:
			return data
	return None


def beos_bitmaps():
	out = []
	resources = rdef_resources(ROOT / "haiku/src/kits/tracker/TrackerIcons.rdef")
	for label, ident in BEOS_SAMPLE:
		for name, kind, data in resources:
			if name == ident and kind == "ICON":
				out.append((label, cmap8(data, 32)))
	return out


def measure(sample):
	rows = []
	for label, path, ident in sample:
		data = load(path, ident)
		if data is None:
			rows.append((label, None))
			continue
		try:
			icon = parse(data)
		except Exception as error:	# noqa: BLE001 - research tool
			rows.append((label, f"parse error: {error}"))
			continue
		angles = edge_angles(icon)
		buckets = {}
		total = sum(l for a, l in angles) or 1
		oblique = sum(l for a, l in angles if classify(a) not in ("horizontal", "vertical")) or 1
		for a, l in angles:
			k = classify(a)
			buckets[k] = buckets.get(k, 0) + l
		lights = light_directions(icon)
		shadow = shadow_direction(icon)
		img32 = render(icon, 32)
		rows.append((label, {
			"edges": len(angles),
			"vertical": buckets.get("vertical", 0) / total,
			"horizontal": buckets.get("horizontal", 0) / total,
			"down12": buckets.get("1:2 down (+26.6)", 0) / oblique,
			"up11": buckets.get("1:1 up (-45)", 0) / oblique,
			"up12": buckets.get("1:2 up (-26.6)", 0) / oblique,
			"down11": buckets.get("1:1 down (+45)", 0) / oblique,
			"other": buckets.get("other", 0) / oblique,
			"lights": lights,
			"shadow": shadow,
			"outline": outline_share(img32),
			"pure": pure_colours(icon),
			"angles": angles,
		}))
	return rows


def report(title, rows):
	print(f"\n## {title}\n")
	print("| Icon | straight edges | vertical | horizontal | of oblique: 1:2 down | 1:1 up | "
		"1:2 up | 1:1 down | other | light from (linear gradients) | shadow | dark outline | pure RGB |")
	print("|---|---|---|---|---|---|---|---|---|---|---|---|---|")
	all_lights = []
	for label, m in rows:
		if m is None or isinstance(m, str):
			print(f"| {label} | {m or 'not found'} |||||||||||")
			continue
		all_lights.extend(m["lights"])
		counts = {}
		for d in m["lights"]:
			counts[compass(d)] = counts.get(compass(d), 0) + 1
		light = ", ".join(f"{k} {v}" for k, v in sorted(counts.items(), key=lambda kv: -kv[1])[:3]) or "-"
		if m["shadow"]:
			left, right, below = m["shadow"]
			side = "right" if right > left + 1 else "left" if left > right + 1 else "under"
			shadow = f"{side} (L {left:+.0f}, R {right:+.0f}, below {below:+.0f})"
		else:
			shadow = "-"
		print(f"| {label} | {m['edges']} | {m['vertical']:.0%} | {m['horizontal']:.0%} | "
			f"{m['down12']:.0%} | {m['up11']:.0%} | {m['up12']:.0%} | {m['down11']:.0%} | "
			f"{m['other']:.0%} | {light} | {shadow} | {m['outline']:.0%} | {m['pure']} |")
	counts = {}
	for d in all_lights:
		counts[compass(d)] = counts.get(compass(d), 0) + 1
	share = {}
	tot_obl = 0
	for label, m in rows:
		if isinstance(m, dict):
			for a, l in m["angles"]:
				k = classify(a)
				if k not in ("horizontal", "vertical"):
					tot_obl += l
					share[k] = share.get(k, 0) + l
	print("\nOblique edges over the whole set, by length: " + ", ".join(
		f"{k} {v / max(1, tot_obl):.0%}" for k, v in sorted(share.items(), key=lambda kv: -kv[1])))
	print(f"\nAll linear gradients ({len(all_lights)}): " + ", ".join(
		f"{k} {v} ({v / max(1, len(all_lights)):.0%})" for k, v in sorted(counts.items(), key=lambda kv: -kv[1])))
	hist = {}
	for label, m in rows:
		if isinstance(m, dict):
			for a, l in m["angles"]:
				if abs(a) > 3 and abs(abs(a) - 90) > 3:
					k = int(round(a / 2.0)) * 2
					hist[k] = hist.get(k, 0) + l
	top = sorted(hist.items(), key=lambda kv: -kv[1])[:10]
	tot = sum(hist.values()) or 1
	print("Oblique edge angles, top 10 (2 degree bins, by length): " + ", ".join(
		f"{k:+d} deg {v / tot:.0%}" for k, v in top))


def beos_measure():
	print("\n## BeOS bitmaps (Tracker, Be Inc., Open Tracker license)\n")
	for label, img in beos_bitmaps():
		print(f"- {label}: dark outline {outline_share(img):.0%}, "
			f"edge runs {bitmap_runs(img)}")


def bitmap_runs(img):
	"""Lengths of horizontal runs along the top silhouette edge: a 1:2 edge
	steps one row every two pixels."""
	w, h = img.size
	px = img.load()
	tops = []
	for x in range(w):
		top = None
		for y in range(h):
			if px[x, y][3] > 0:
				top = y
				break
		tops.append(top)
	runs = []
	current = 1
	for a, b in zip(tops, tops[1:]):
		if a is None or b is None:
			if current > 1:
				runs.append(current)
			current = 1
			continue
		if a == b:
			current += 1
		else:
			runs.append(current)
			current = 1
	runs.append(current)
	return runs


# --- pictures ----------------------------------------------------------------

def sheet(entries, size, path, label_height=28, columns=None):
	columns = columns or len(entries)
	rows = (len(entries) + columns - 1) // columns
	cell = size + 24
	img = Image.new("RGBA", (columns * cell, rows * (cell + label_height)), (255, 255, 255, 255))
	draw = ImageDraw.Draw(img)
	for i, (label, icon_img) in enumerate(entries):
		x = (i % columns) * cell + 12
		y = (i // columns) * (cell + label_height) + 12
		img.alpha_composite(icon_img, (x, y))
		draw.text((x, y + size + 4), label[:22], fill=(40, 40, 40, 255))
	img.convert("RGB").save(path)


def grid_overlay(icon_img, size, path):
	"""The icon on a faint grid of the Haiku floor axes (blue: one down per
	two right; red: one up per one right), with the two axes drawn through
	the lowest opaque point of the icon."""
	img = Image.new("RGBA", (size, size), (255, 255, 255, 255))
	px = icon_img.load()
	lowest = None
	for y in range(size - 1, -1, -1):
		for x in range(size):
			if px[x, y][3] > 200:
				lowest = (x, y)
				break
		if lowest:
			break
	lx, ly = lowest
	draw = ImageDraw.Draw(img)
	step = size / 8
	for k in range(-16, 17):
		o = k * step
		draw.line([(0, ly + o - lx * 0.5), (size, ly + o + (size - lx) * 0.5)],
			fill=(170, 195, 240, 255), width=1)
		draw.line([(0, ly + o + lx), (size, ly + o - (size - lx))],
			fill=(240, 180, 175, 255), width=1)
	img.alpha_composite(icon_img)
	over = Image.new("RGBA", (size, size), (0, 0, 0, 0))
	d = ImageDraw.Draw(over)
	d.line([(0, ly - lx * 0.5), (lx, ly)], fill=(43, 108, 214, 200), width=2)
	d.line([(lx, ly), (size, ly - (size - lx))], fill=(214, 58, 47, 200), width=2)
	img.alpha_composite(over)
	img.convert("RGB").save(path)


def render_all():
	size = 96
	beos = [(label.replace("BeOS: ", ""), bmp.resize((size, size), Image.NEAREST))
		for label, bmp in beos_bitmaps()]
	haiku = []
	for label, path, ident in HAIKU_SAMPLE[6:8] + HAIKU_SAMPLE[0:6] + HAIKU_SAMPLE[10:20]:
		data = load(path, ident)
		if data:
			haiku.append((label.replace("Tracker: ", ""), render(parse(data), size)))
	r5 = []
	for label, path, ident in R5_SAMPLE:
		data = load(path, ident)
		if data:
			r5.append((label, render(parse(data), size)))
	sheet(beos + haiku[:2], size, OUT / "beos-vs-haiku-query-volume.png")
	sheet(haiku, size, OUT / "haiku-sample.png", columns=6)
	sheet(r5, size, OUT / "r5-sample.png", columns=6)
	# side by side at the sizes people see
	trio = []
	for label, path, ident in (HAIKU_SAMPLE[10], HAIKU_SAMPLE[13], HAIKU_SAMPLE[3],
			R5_SAMPLE[0], R5_SAMPLE[2], R5_SAMPLE[3]):
		data = load(path, ident)
		trio.append((label, parse(data)))
	rows = []
	for s in (16, 32, 64):
		for label, icon in trio:
			rows.append((f"{label} {s}", render(icon, s)))
	img = Image.new("RGBA", (6 * 110, 3 * 110), (255, 255, 255, 255))
	draw = ImageDraw.Draw(img)
	for i, (label, im) in enumerate(rows):
		x = (i % 6) * 110 + 20
		y = (i // 6) * 110 + 10
		img.alpha_composite(im, (x, y))
		draw.text((x - 10, y + 72), label[:18], fill=(40, 40, 40, 255))
	img.convert("RGB").save(OUT / "haiku-vs-r5-sizes.png")
	for label, path, ident in [x for x in HAIKU_SAMPLE + R5_SAMPLE
			if x[0] in ("Tracker: volume", "Tracker: app", "DiskProbe", "Expander",
				"Writan", "Settings (pebble + wrench)")]:
		data = load(path, ident)
		name = re.sub(r"[^a-z0-9]+", "-", label.lower()).strip("-")
		grid_overlay(render(parse(data), 192), 192, OUT / f"axes-{name}.png")


def outside_sample(folder, listing):
	"""Icons from a folder outside the tree (for example a sample from
	hvif-store.art), listed as 'id|title|author|license' lines; the files
	are <id>.hvif. Nothing is copied into the tree."""
	sample = []
	for line in pathlib.Path(listing).read_text(encoding="utf-8").splitlines():
		if not line.strip():
			continue
		ident, title, author, licence = line.split("|")
		sample.append((f"{title} ({author}, {licence})",
			str(pathlib.Path(folder) / f"{ident}.hvif"), None))
	return sample


def main():
	if len(sys.argv) > 3 and sys.argv[1] == "outside":
		sample = outside_sample(sys.argv[2], sys.argv[3])
		report("Outside sample", measure(sample))
		if len(sys.argv) > 4:
			entries = [(label.split(" (")[0], render(parse(load(path, None)), 64))
				for label, path, ident in sample]
			sheet(entries, 64, pathlib.Path(sys.argv[4]), columns=10)
		return
	if len(sys.argv) > 1 and sys.argv[1] == "render":
		render_all()
		return
	report("Haiku (vector, in the tree)", measure(HAIKU_SAMPLE))
	report("R5 (own icons)", measure(R5_SAMPLE))
	beos_measure()


if __name__ == "__main__":
	main()
