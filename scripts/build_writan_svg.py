#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Build the Writan icon as SVG (owner's choice, 4 Dec 2026, mockup 11).

The design is flat on a 200 x 200 tile:
- the word "writan" drawn as plain outlines, so no font is needed;
- a text bar in the R5 pebble colours.

A perspective (homography) puts the tile at the angle the owner chose. The
corners were measured from the reference. HVIF has a perspective transformer
(TRANSFORMER_TYPE_PERSPECTIVE, 9 floats), so the HVIF can keep the flat paths
plus the same matrix.

This script bakes the matrix into the points for an SVG preview:
- writan-icon.svg: the full icon, used from 48 px;
- writan-icon-small.svg: only the bar, for 32 and 16 px (HVIF LOD scale);
- writan-icon-flat.svg: the flat design, with the matrix in a comment.

No filters and no blur, only shapes and gradients HVIF can hold.
"""
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "distro" / "artwork"
S = 200.0

# Measured tile corners (TL, TR, BR, BL) mapped into a 256 box
# (reference static.ia.net/2024/09/writer-version4.webp), then into 64 units.
Q256 = [(13, 27), (212.3, 13), (243, 210.6), (30, 242.4)]
VIEW = 256.0


def homography(q):
	(x0, y0), (x1, y1), (x2, y2), (x3, y3) = q
	dx1, dx2, dy1, dy2 = x1 - x2, x3 - x2, y1 - y2, y3 - y2
	sx, sy = x0 - x1 + x2 - x3, y0 - y1 + y2 - y3
	den = dx1 * dy2 - dx2 * dy1
	g = (sx * dy2 - dx2 * sy) / den
	h = (dx1 * sy - sx * dy1) / den
	a, b, c = x1 - x0 + g * x1, x3 - x0 + h * x3, x0
	d, e, f = y1 - y0 + g * y1, y3 - y0 + h * y3, y0
	# from unit square; scale the input by 1/S
	return (a / S, b / S, c, d / S, e / S, f, g / S, h / S, 1.0)


M = homography(Q256)


def proj(x, y):
	a, b, c, d, e, f, g, h, i = M
	w = g * x + h * y + i
	return ((a * x + b * y + c) / w, (d * x + e * y + f) / w)


# ---- flat geometry: lists of subpaths, each a list of ('M'|'L'|'C', points)

def rect(x0, y0, x1, y1):
	return [[('M', [(x0, y0)]), ('L', [(x1, y0)]), ('L', [(x1, y1)]),
		('L', [(x0, y1)])]]


def rrect(x0, y0, x1, y1, r):
	k = 0.5523 * r
	return [[('M', [(x0 + r, y0)]), ('L', [(x1 - r, y0)]),
		('C', [(x1 - r + k, y0), (x1, y0 + r - k), (x1, y0 + r)]),
		('L', [(x1, y1 - r)]),
		('C', [(x1, y1 - r + k), (x1 - r + k, y1), (x1 - r, y1)]),
		('L', [(x0 + r, y1)]),
		('C', [(x0 + r - k, y1), (x0, y1 - r + k), (x0, y1 - r)]),
		('L', [(x0, y0 + r)]),
		('C', [(x0, y0 + r - k), (x0 + r - k, y0), (x0 + r, y0)])]]


def ellipse(cx, cy, rx, ry, reverse=False):
	k = 0.5523
	pts = [
		('M', [(cx, cy - ry)]),
		('C', [(cx + k * rx, cy - ry), (cx + rx, cy - k * ry), (cx + rx, cy)]),
		('C', [(cx + rx, cy + k * ry), (cx + k * rx, cy + ry), (cx, cy + ry)]),
		('C', [(cx - k * rx, cy + ry), (cx - rx, cy + k * ry), (cx - rx, cy)]),
		('C', [(cx - rx, cy - k * ry), (cx - k * rx, cy - ry), (cx, cy - ry)])]
	if reverse:
		# same ellipse, drawn the other way, for the hole
		pts = [
			('M', [(cx, cy - ry)]),
			('C', [(cx - k * rx, cy - ry), (cx - rx, cy - k * ry), (cx - rx, cy)]),
			('C', [(cx - rx, cy + k * ry), (cx - k * rx, cy + ry), (cx, cy + ry)]),
			('C', [(cx + k * rx, cy + ry), (cx + rx, cy + k * ry), (cx + rx, cy)]),
			('C', [(cx + rx, cy - k * ry), (cx + k * rx, cy - ry), (cx, cy - ry)])]
	return [pts]


def poly(points):
	return [[('M', [points[0]])] + [('L', [p]) for p in points[1:]]]



# ---- Manrope Bold (distro/fonts/manrope, OFL-1.1), R5's brand font.
# A small TrueType reader (cmap 4, loca, glyf, hmtx), so no extra tools.
import struct
FONT = Path(__file__).resolve().parents[1] / "distro" / "fonts" / "manrope" / "manrope-bold.ttf"


def read_font(path):
	data = path.read_bytes()
	n = struct.unpack(">H", data[4:6])[0]
	tables = {}
	for i in range(n):
		tag, _, off, length = struct.unpack(">4sIII", data[12 + 16 * i:28 + 16 * i])
		tables[tag.decode()] = (off, length)
	def t(name):
		o, l = tables[name]
		return data[o:o + l]
	head, maxp, hhea, hmtx, loca, glyf, cmap, os2 = (t(x) for x in
		("head", "maxp", "hhea", "hmtx", "loca", "glyf", "cmap", "OS/2"))
	upem = struct.unpack(">H", head[18:20])[0]
	long_loca = struct.unpack(">h", head[50:52])[0] == 1
	nglyphs = struct.unpack(">H", maxp[4:6])[0]
	nmetrics = struct.unpack(">H", hhea[34:36])[0]
	xheight = struct.unpack(">h", os2[86:88])[0]
	if long_loca:
		offs = struct.unpack(">%dI" % (nglyphs + 1), loca[:4 * (nglyphs + 1)])
	else:
		offs = [v * 2 for v in struct.unpack(">%dH" % (nglyphs + 1), loca[:2 * (nglyphs + 1)])]
	# cmap format 4
	cmap_map = {}
	ntab = struct.unpack(">H", cmap[2:4])[0]
	for i in range(ntab):
		pid, eid, off = struct.unpack(">HHI", cmap[4 + 8 * i:12 + 8 * i])
		if struct.unpack(">H", cmap[off:off + 2])[0] != 4:
			continue
		sub = cmap[off:]
		segx2 = struct.unpack(">H", sub[6:8])[0]
		segs = segx2 // 2
		ends = struct.unpack(">%dH" % segs, sub[14:14 + segx2])
		starts = struct.unpack(">%dH" % segs, sub[16 + segx2:16 + 2 * segx2])
		deltas = struct.unpack(">%dh" % segs, sub[16 + 2 * segx2:16 + 3 * segx2])
		ro_pos = 16 + 3 * segx2
		ros = struct.unpack(">%dH" % segs, sub[ro_pos:ro_pos + segx2])
		for k in range(segs):
			for ch in range(starts[k], ends[k] + 1):
				if ch == 0xFFFF:
					continue
				if ros[k] == 0:
					gid = (ch + deltas[k]) & 0xFFFF
				else:
					p = ro_pos + 2 * k + ros[k] + 2 * (ch - starts[k])
					gid = struct.unpack(">H", sub[p:p + 2])[0]
					if gid:
						gid = (gid + deltas[k]) & 0xFFFF
				cmap_map.setdefault(ch, gid)
		break
	def advance(gid):
		k = min(gid, nmetrics - 1)
		return struct.unpack(">H", hmtx[4 * k:4 * k + 2])[0]
	def contours(gid):
		g = glyf[offs[gid]:offs[gid + 1]]
		if not g:
			return []
		nc = struct.unpack(">h", g[0:2])[0]
		if nc < 0:
			raise SystemExit("composite glyph %d not supported" % gid)
		ends_ = struct.unpack(">%dH" % nc, g[10:10 + 2 * nc])
		npts = ends_[-1] + 1
		p = 10 + 2 * nc
		ilen = struct.unpack(">H", g[p:p + 2])[0]
		p += 2 + ilen
		flags = []
		while len(flags) < npts:
			f = g[p]; p += 1
			flags.append(f)
			if f & 8:
				r = g[p]; p += 1
				flags += [f] * r
		def coords(short, same):
			nonlocal p
			v, out = 0, []
			for f in flags:
				if f & short:
					d = g[p]; p += 1
					v += d if f & same else -d
				elif not f & same:
					v += struct.unpack(">h", g[p:p + 2])[0]; p += 2
				out.append(v)
			return out
		xs = coords(2, 16)
		ys = coords(4, 32)
		res, start = [], 0
		for e in ends_:
			res.append([(xs[i], ys[i], flags[i] & 1) for i in range(start, e + 1)])
			start = e + 1
		return res
	return upem, xheight, cmap_map, advance, contours


def glyph_subpaths(contour_list, ox, base, scale):
	"""TrueType quadratic contours to ('M'|'L'|'Q') subpaths in flat space."""
	out = []
	for c in contour_list:
		pts = [(ox + x * scale, base - y * scale, on) for x, y, on in c]
		if not pts[0][2]:
			# start on an on-curve point
			if pts[-1][2]:
				pts = [pts[-1]] + pts[:-1]
			else:
				mid = ((pts[0][0] + pts[-1][0]) / 2, (pts[0][1] + pts[-1][1]) / 2, 1)
				pts = [mid] + pts
		sp = [('M', [pts[0][:2]])]
		i, n = 1, len(pts)
		ring = pts[1:] + [pts[0]]
		pending = None
		for x, y, on in ring:
			if on:
				if pending:
					sp.append(('Q', [pending, (x, y)]))
					pending = None
				else:
					sp.append(('L', [(x, y)]))
			else:
				if pending:
					mid = ((pending[0] + x) / 2, (pending[1] + y) / 2)
					sp.append(('Q', [pending, mid]))
				pending = (x, y)
		out.append(sp)
	return out


TRACK = -0.045  # tighter than the font's own spacing, like the reference


def word_paths(parts, left, right, base, xh_target):
	"""parts: list of (text, font file). One scale for all, so the weights match."""
	fonts = {}
	for _, f in parts:
		if f not in fonts:
			fonts[f] = read_font(FONT.parent / f)
	upem, xh = next(iter(fonts.values()))[:2]
	track = TRACK * upem
	seq = [(ch, fonts[f]) for text, f in parts for ch in text]
	width_units = sum(fo[3](fo[2][ord(ch)]) + track for ch, fo in seq) - track
	scale = (right - left) / width_units
	paths, ox = [], left
	for ch, fo in seq:
		gid = fo[2][ord(ch)]
		paths += glyph_subpaths(fo[4](gid), ox, base, scale)
		ox += (fo[3](gid) + track) * scale
	return paths, xh * scale


# The old hand-drawn word (no longer used):
# The word: bold grotesque lettering, baseline 131, x-height 38 (top 93),
# ascender 78. Drawn from x 12 and squeezed to end at 168 (0.84 of the tile).
BASE, XTOP = 131.0, 93.0
letters = []
letters += poly([(12, 93), (21, 93), (25.6, 117), (30.2, 93), (36.8, 93),
	(41.4, 117), (46, 93), (55, 93), (46, 131), (37, 131), (33.5, 112),
	(30, 131), (21, 131)])                                           # w
letters += rect(58, 93, 67.5, 131)                                   # r stem
letters += [[('M', [(67.5, 104)]),
	('C', [(69.5, 96.5), (73.5, 92.5), (79.5, 92.5)]),
	('L', [(79.5, 101.5)]),
	('C', [(73, 101.5), (67.5, 104.5), (67.5, 113)])]]                 # r arm
letters += rect(82, 93, 91.5, 131)                                   # i stem
letters += rrect(82, 78, 91.5, 87.5, 2)                              # i dot
letters += [[('M', [(97, 82)]), ('L', [(106.5, 82)]), ('L', [(106.5, 93)]),
	('L', [(113, 93)]), ('L', [(113, 101)]), ('L', [(106.5, 101)]),
	('L', [(106.5, 118.5)]),
	('C', [(106.5, 122), (108, 123.3), (111, 123.3)]),
	('L', [(113, 123.3)]), ('L', [(113, 131)]), ('L', [(109, 131)]),
	('C', [(100.5, 131), (97, 127.5), (97, 119.5)]),
	('L', [(97, 101)]), ('L', [(93.5, 101)]), ('L', [(93.5, 93)]),
	('L', [(97, 93)])]]                                              # t
letters += ellipse(128.5, 112, 12.8, 19.4)                           # a bowl
letters += ellipse(129.3, 112, 4.6, 11.2, reverse=True)              # a hole
letters += rect(136.5, 93, 146, 131)                                 # a stem
letters += rect(149, 93, 158.5, 131)                                 # n stem
letters += [[('M', [(158.5, 101.5)]),
	('C', [(161, 95.5), (165.5, 92.3), (171, 92.3)]),
	('C', [(178, 92.3), (182, 96.8), (182, 105)]),
	('L', [(182, 131)]), ('L', [(172.5, 131)]), ('L', [(172.5, 107)]),
	('C', [(172.5, 102.6), (170.6, 100.6), (167.2, 100.6)]),
	('C', [(162.2, 100.6), (158.5, 104.5), (158.5, 110)])]]          # n arch

SQUEEZE = (168.0 - 12.0) / (182.0 - 12.0)


def squeeze(subpaths):
	return [[(op, [(12 + (x - 12) * SQUEEZE, y) for x, y in pts])
		for op, pts in sp] for sp in subpaths]


word, WORD_XH = word_paths([("W", "manrope-bold.ttf"), ("ritan", "manrope-regular.ttf")], 9.0, 166.0, 131.0, 38.0)
tile = rrect(0, 0, 200, 200, 14)
shadow_far = rrect(3, 8, 205, 210, 16)
shadow_near = rrect(2, 5, 202, 205, 15)
bar = rect(167, 40, 181, 156)
bar_side = None  # the reference has no side face
# shadow to the lower left, as in the reference (measured: grey left of and under the bar)
bar_shadow = rect(163, 45, 178, 164)
bar_shadow_soft = rect(161, 46, 179, 168)
small_bar = rect(87, 26, 113, 174)
small_side = None
small_shadow = rect(81, 33, 108, 184)
small_shadow_soft = rect(78, 35, 110, 189)


def d_of(subpaths, f=proj):
	out = []
	for sp in subpaths:
		for op, pts in sp:
			out.append(op + " " + " ".join("%.2f,%.2f" % f(x, y) for x, y in pts))
		out.append("Z")
	return " ".join(out)


def ident(x, y):
	return (x, y)


PEBBLE = ['<stop offset="0" stop-color="#0084ff"/>',
	'<stop offset=".45" stop-color="#3898ff"/>',
	'<stop offset=".72" stop-color="#65b891"/>',
	'<stop offset="1" stop-color="#ffb800"/>']
PEBBLE_DARK = ['<stop offset="0" stop-color="#005fbf"/>',
	'<stop offset=".45" stop-color="#2a6fc0"/>',
	'<stop offset=".72" stop-color="#4a8a6c"/>',
	'<stop offset="1" stop-color="#c78f00"/>']


def grad(gid, stops, p0, p1, f):
	(x0, y0), (x1, y1) = f(*p0), f(*p1)
	return ('<linearGradient id="%s" gradientUnits="userSpaceOnUse" '
		'x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f">%s</linearGradient>'
		% (gid, x0, y0, x1, y1, "".join(stops)))


HEADER = """<!--
  SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
  SPDX-License-Identifier: GPL-3.0-or-later
  Writan app icon, owner's choice 4 Dec 2026 (docs/design/WRITAN.md, "Icon").
  Made by build_writan_svg.py. The bar uses the R5 pebble colours
  (distro/artwork/brand-kit/r5-symbol.svg), so this file is GPL-3.0-or-later like
  distro/artwork/. The word is Manrope, W in Bold and ritan in Regular (distro/fonts/manrope,
  OFL-1.1, R5's brand font),
  turned into outlines; the OFL allows that in artwork.
  %s
-->
"""


def icon(small, f, view):
	g = [grad("tile", ['<stop offset="0" stop-color="#ffffff"/>',
			'<stop offset=".55" stop-color="#f6f6f7"/>',
			'<stop offset="1" stop-color="#e8e8eb"/>'], (60, 0), (110, 200), f),
		grad("bar", PEBBLE, (174, 40), (174, 156), f),
		grad("side", PEBBLE_DARK, (185, 42), (185, 157), f),
		grad("sbar", PEBBLE, (100, 26), (100, 174), f),
		grad("sside", PEBBLE_DARK, (115, 29), (115, 176), f)]
	body = ['<path d="%s" fill="#000" opacity=".16"/>' % d_of(shadow_far, f),
		'<path d="%s" fill="#000" opacity=".22"/>' % d_of(shadow_near, f),
		'<path d="%s" fill="url(#tile)" stroke="#000" stroke-opacity=".12" '
		'stroke-width="1"/>' % d_of(tile, f)]
	if small:
		body += ['<path d="%s" fill="#000" opacity=".12"/>' % d_of(small_shadow_soft, f),
			'<path d="%s" fill="#000" opacity=".2"/>' % d_of(small_shadow, f),
			'<path d="%s" fill="url(#sbar)"/>' % d_of(small_bar, f)]
	else:
		body += ['<path d="%s" fill="#232323" fill-rule="nonzero"/>' % d_of(word, f),
			'<path d="%s" fill="#000" opacity=".12"/>' % d_of(bar_shadow_soft, f),
			'<path d="%s" fill="#000" opacity=".2"/>' % d_of(bar_shadow, f),
			'<path d="%s" fill="url(#bar)"/>' % d_of(bar, f)]
	return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="%s" width="512" '
		'height="512">\n<defs>%s</defs>\n%s\n</svg>\n'
		% (view, "".join(g), "\n".join(body)))



def write(name, text):
	with open(OUT / name, "w", encoding="utf-8", newline="\n") as file:
		file.write(text)


def main():
	matrix_note = "Perspective (flat 200x200 -> 256 box): " + ", ".join(
		"%.6g" % v for v in M)
	write("writan-icon.svg",
		HEADER % "Full icon, from 48 px." + icon(False, proj, "0 0 256 256"))
	write("writan-icon-small.svg",
		HEADER % "Small icon, 32 px and below: the bar only." + icon(True, proj,
			"0 0 256 256"))
	write("writan-icon-flat.svg",
		HEADER % matrix_note + icon(False, ident, "-10 -10 220 220"))
	print("written; x-height %.1f of 200; " % WORD_XH + matrix_note)


if __name__ == "__main__":
	main()
