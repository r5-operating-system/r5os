# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The wave pebble in perspective, round 1 (owner, 20 Dec 2026, "just for
fun").

The pebble has one source (AGENTS.md, "The pebble"): these sketches do not
draw it, they read distro/artwork/r5-symbol.hvif, render it as it is and
lay that picture on a plane of Haiku's floor axes (an affine map, as the
floor is a parallel projection). The thickness is the same picture,
darker, stacked behind; the black line and the shadow come from its
silhouette. A design sheet only: no program shows these.

	W1  lying on the floor, a flat stone
	W2  standing, facing toward the left
	W3  leaning back, as the Login card
	W4  standing, facing toward the right

	py docs/design/icon-perspective/pebble_sketches.py
"""

import math

from PIL import Image, ImageChops

import measure_icons as mi
from writan_sketches import LINE_WIDTH, REACH, RISE, Scene, band, black
from patience_sketches import sheet

PEBBLE = mi.parse((mi.ROOT / "distro" / "artwork" / "r5-symbol.hvif").read_bytes())
SOURCE = 512		# the pebble rendered at this size, then mapped


def _affine(sc, plane, cast=False):
	"""The 2x3 map from SOURCE pixels to sketch pixels for `plane`, a
	function (x, y) in 0..1 -> (u, v, h)."""
	k = sc.s.k

	def screen(x, y):
		u, v, h = plane(x, y)
		if cast:
			px, py = sc.p(u, v, 0)
			return (px + h * REACH) * k, (py - h * RISE) * k
		px, py = sc.p(u, v, h)
		return px * k, py * k

	o = screen(0, 0)
	ex = screen(1, 0)
	ey = screen(0, 1)
	a, b = (ex[0] - o[0]) / SOURCE, (ey[0] - o[0]) / SOURCE
	c, d = (ex[1] - o[1]) / SOURCE, (ey[1] - o[1]) / SOURCE
	det = a * d - b * c
	# inverse: source = M^-1 (out - o)
	ia, ib, ic, id_ = d / det, -b / det, -c / det, a / det
	return (ia, ib, -(ia * o[0] + ib * o[1]), ic, id_, -(ic * o[0] + id_ * o[1]))


def _warp(sc, image, plane, cast=False):
	return image.transform((sc.s.w, sc.s.w), Image.AFFINE, _affine(sc, plane, cast), Image.BICUBIC)


def pebble(sc, plane_at, depth, steps=10):
	"""plane_at(t) is the plane at depth t (0 = the face); the face is
	drawn last, the rim behind it from t = depth to 0."""
	face = mi.render(PEBBLE, SOURCE)
	alpha = face.split()[3]
	rim = Image.merge("RGBA", [c.point(lambda v: int(v * 0.62)) for c in face.split()[:3]] + [alpha])
	# the shadow: every layer cast on the floor
	shadow = Image.new("L", (sc.s.w, sc.s.w), 0)
	for i in range(steps + 1):
		shadow = ImageChops.lighter(shadow, _warp(sc, alpha, plane_at(depth * i / steps), cast=True))
	layer = Image.new("RGBA", (sc.s.w, sc.s.w), (0, 0, 0, 104))
	layer.putalpha(shadow.point(lambda v: v * 104 // 255))
	sc.s.img.alpha_composite(layer)
	for i in range(steps, 0, -1):
		w = _warp(sc, rim, plane_at(depth * i / steps))
		sc.s.img.alpha_composite(w)
		sc.s.silhouette = ImageChops.lighter(sc.s.silhouette, w.split()[3])
	w = _warp(sc, face, plane_at(0))
	sc.s.img.alpha_composite(w)
	sc.s.silhouette = ImageChops.lighter(sc.s.silhouette, w.split()[3])


def finish(sc):
	black(sc, band(sc.s.silhouette, LINE_WIDTH))
	return sc.s.done(wrench=False)


def w1(size, D=50.0, T=3.0):
	sc = Scene(size, (39, 64))
	# x across the picture toward the right = -u, y down = -v... lying flat:
	# the picture's top toward the back (v up), its left toward u
	pebble(sc, lambda t: (lambda x, y: (D * (1 - x), D * (1 - y), T - t)), T)
	return finish(sc)


def w2(size, D=44.0, T=4.0):
	sc = Scene(size, (49, 62))
	pebble(sc, lambda t: (lambda x, y: (D * (1 - x), t, D * (1 - y))), T)
	return finish(sc)


def w3(size, D=42.0, T=4.0, lean=math.radians(20)):
	sc = Scene(size, (46, 63))

	def plane(t):
		def at(x, y):
			s = D * (1 - y)
			return (D * (1 - x), t * math.cos(lean) + s * math.sin(lean), s * math.cos(lean) - t * math.sin(lean))
		return at
	pebble(sc, plane, T)
	return finish(sc)


def w4(size, D=42.0, T=4.0):
	sc = Scene(size, (16, 62))
	pebble(sc, lambda t: (lambda x, y: (t, D * x, D * (1 - y))), T)
	return finish(sc)


SKETCHES = [("W1 lying", w1), ("W2 standing, left", w2), ("W3 leaning", w3), ("W4 standing, right", w4)]


def main():
	sheet([("Pebble (the source)", lambda z: mi.render(PEBBLE, z))] + SKETCHES, "pebble-round1")


if __name__ == "__main__":
	main()
