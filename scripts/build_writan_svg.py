#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Build the Writan icon as SVG (owner's choice, 4 Dec 2026).

The design is flat on a 200 x 200 tile: a white tile with one text bar in the
R5 pebble colours, its shadow to the lower left. The owner first chose the
word "Writan" beside the bar, then kept only the bar, at every size.

A perspective (homography) puts the tile at the angle the owner chose. The
corners were measured from the owner's reference picture. HVIF has a
perspective transformer (TRANSFORMER_TYPE_PERSPECTIVE, 9 floats), so the HVIF
keeps the flat paths plus the same matrix (scripts/generate-writan-icons.py).

This script bakes the matrix into the points for an SVG preview:
- writan-icon.svg: the icon;
- writan-icon-flat.svg: the flat design, with the matrix in a comment.

No filters and no blur, only shapes and gradients HVIF can hold.
"""
from pathlib import Path

OUT = Path(__file__).resolve().parents[1] / "distro" / "artwork"
S = 200.0

# Measured tile corners (TL, TR, BR, BL) mapped into a 256 box, then into
# 64 units.
Q256 = [(13, 27), (212.3, 13), (243, 210.6), (30, 242.4)]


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


def d_of(subpaths, f=proj):
	out = []
	for sp in subpaths:
		for op, pts in sp:
			out.append(op + " " + " ".join("%.2f,%.2f" % f(x, y) for x, y in pts))
		out.append("Z")
	return " ".join(out)


def ident(x, y):
	return (x, y)


def grad(gid, stops, p0, p1, f):
	(x0, y0), (x1, y1) = f(*p0), f(*p1)
	return ('<linearGradient id="%s" gradientUnits="userSpaceOnUse" '
		'x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f">%s</linearGradient>'
		% (gid, x0, y0, x1, y1, "".join(stops)))


tile = rrect(0, 0, 200, 200, 14)
shadow_far = rrect(3, 8, 205, 210, 16)
shadow_near = rrect(2, 5, 202, 205, 15)
bar = rect(87, 26, 113, 174)
# shadow to the lower left, as in the reference
bar_shadow = rect(81, 33, 108, 184)
bar_shadow_soft = rect(78, 35, 110, 189)


PEBBLE = ['<stop offset="0" stop-color="#0084ff"/>',
	'<stop offset=".45" stop-color="#3898ff"/>',
	'<stop offset=".72" stop-color="#65b891"/>',
	'<stop offset="1" stop-color="#ffb800"/>']
TILE = ['<stop offset="0" stop-color="#ffffff"/>',
	'<stop offset=".55" stop-color="#f6f6f7"/>',
	'<stop offset="1" stop-color="#e8e8eb"/>']
# Gradient ends in flat units, shared with generate-writan-icons.py.
TILE_GRADIENT = ((60, 0), (110, 200))
BAR_GRADIENT = ((100, 26), (100, 174))


HEADER = """<!--
  SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
  SPDX-License-Identifier: GPL-3.0-or-later
  Writan app icon, owner's choice 4 Dec 2026 (docs/design/WRITAN.md, "App icon").
  Made by scripts/build_writan_svg.py. The bar uses the R5 pebble colours
  (distro/artwork/brand-kit/r5-symbol.svg), so this file is GPL-3.0-or-later like
  distro/artwork/.
  %s
-->
"""


def icon(f, view):
	g = [grad("tile", TILE, *TILE_GRADIENT, f),
		grad("bar", PEBBLE, *BAR_GRADIENT, f)]
	body = ['<path d="%s" fill="#000" opacity=".16"/>' % d_of(shadow_far, f),
		'<path d="%s" fill="#000" opacity=".22"/>' % d_of(shadow_near, f),
		'<path d="%s" fill="url(#tile)" stroke="#000" stroke-opacity=".12" '
		'stroke-width="1"/>' % d_of(tile, f),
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
	write("writan-icon.svg", HEADER % "The icon, at every size."
		+ icon(proj, "0 0 256 256"))
	write("writan-icon-flat.svg", HEADER % matrix_note
		+ icon(ident, "-10 -10 220 220"))
	print(matrix_note)


if __name__ == "__main__":
	main()
