#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Build the Sendan icon as SVG (owner's choice, 9 Dec 2026).

docs/design/MAIL.md, decision 25: Writan's tile, perspective and shadows
(scripts/build_writan_svg.py), so the two read as one family, with an
envelope drawn as one line in the R5 pebble colours, its shadow to the lower
left, no black outline. The envelope is one even-odd shape: the outer edge,
the inner edge as a hole, and the flap as a band inside it. The outer edge
runs clockwise and the hole the other way, so the shape fills the same under
the non-zero rule.

This script writes:
- distro/artwork/sendan-icon.svg: the icon, the matrix baked into the points;
- distro/artwork/sendan-icon-flat.svg: the flat design, the matrix in a
  comment.

scripts/generate-sendan-icon.py writes the HVIF from the same geometry.
"""
from pathlib import Path

import build_writan_svg as writan

OUT = Path(__file__).resolve().parents[1] / "distro" / "artwork"


def envelope(dx=0.0, dy=0.0):
	"""The envelope line, 16 wide, moved by (dx, dy) for a shadow."""
	def at(points):
		return [(x + dx, y + dy) for x, y in points]
	outer = at([(32, 48), (168, 48), (168, 154), (32, 154)])
	inner = at([(48, 64), (48, 138), (152, 138), (152, 64)])
	flap = at([(48, 64), (48, 73.08), (100, 116.41), (152, 73.08), (152, 64),
		(137.9, 64), (100, 95.59), (62.1, 64)])
	return (writan.poly(outer) + writan.poly(inner) + writan.poly(flap))


env = envelope()
# shadow to the lower left, as the bar of Writan's icon
env_shadow = envelope(-5, 6)
env_shadow_soft = envelope(-8, 9)

# Gradient ends in flat units, shared with generate-sendan-icon.py.
ENV_GRADIENT = ((40, 40), (165, 165))


HEADER = """<!--
  SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
  SPDX-License-Identifier: GPL-3.0-or-later
  Sendan app icon, owner's choice 9 Dec 2026 (docs/design/MAIL.md, decision 25).
  Writan's tile and perspective (scripts/build_writan_svg.py) with an envelope
  drawn as one line in the R5 pebble colours (distro/artwork/brand-kit/r5-symbol.svg),
  so this file is GPL-3.0-or-later like distro/artwork/.
  %s
-->
"""


def icon(f, view):
	g = [writan.grad("tile", writan.TILE, *writan.TILE_GRADIENT, f),
		writan.grad("env", writan.PEBBLE, *ENV_GRADIENT, f)]
	body = ['<path d="%s" fill="#000" opacity=".16"/>'
			% writan.d_of(writan.shadow_far, f),
		'<path d="%s" fill="#000" opacity=".22"/>'
			% writan.d_of(writan.shadow_near, f),
		'<path d="%s" fill="url(#tile)" stroke="#000" stroke-opacity=".12" '
		'stroke-width="1"/>' % writan.d_of(writan.tile, f),
		'<path d="%s" fill="#000" fill-rule="evenodd" opacity=".12"/>'
			% writan.d_of(env_shadow_soft, f),
		'<path d="%s" fill="#000" fill-rule="evenodd" opacity=".2"/>'
			% writan.d_of(env_shadow, f),
		'<path d="%s" fill="url(#env)" fill-rule="evenodd"/>'
			% writan.d_of(env, f)]
	return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="%s" width="512" '
		'height="512">\n<defs>%s</defs>\n%s\n</svg>\n'
		% (view, "".join(g), "\n".join(body)))


def write(name, text):
	with open(OUT / name, "w", encoding="utf-8", newline="\n") as file:
		file.write(text)


def main():
	matrix_note = "Perspective (flat 200x200 -> 256 box): " + ", ".join(
		"%.6g" % v for v in writan.M)
	write("sendan-icon.svg", HEADER % "The icon, at every size."
		+ icon(writan.proj, "0 0 256 256"))
	write("sendan-icon-flat.svg", HEADER % matrix_note
		+ icon(writan.ident, "-10 -10 220 220"))
	print(matrix_note)


if __name__ == "__main__":
	main()
