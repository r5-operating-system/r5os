#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the R5 icon set to icons/ (owner, 21 Dec 2026).

The icons of 19 and 20 Dec 2026 (docs/ICONS.md, docs/design/ICON-PERSPECTIVE.md)
live in the rdef, .hvif or C files the programs are built from. This script
copies each one to icons/hvif/<name>.hvif and writes icons/svg/<name>.svg
from the same bytes, so people can use them outside R5. The sources stay the
only place to change an icon: change the generator, then run this script.

The pebble and WavePebble 3D are not in the set: the pebble has one source
(AGENTS.md, "The pebble") and is GPL-3.0-or-later like distro/artwork.

Usage (Windows Python or WSL, Python 3; --overview needs Pillow):

	py scripts/export-icons.py            # write icons/hvif and icons/svg
	py scripts/export-icons.py --check    # fail when a file differs
	py scripts/export-icons.py --overview # also write icons/overview.png

The SVG is a translation, not the renderer: HVIF paths, shape matrices and
transformers, linear and radial gradients and the non-zero fill map one to
one. A contour transformer becomes a stroke of the same paint (exact for a
growing contour), a perspective transformer is applied to the points and
control points, and diamond, conic and xy gradients become radial ones.
Shapes are taken at the level of detail of 64 pixels.
"""

from __future__ import annotations

import argparse
import importlib.util
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "icons"

# name, source, resource (None: the file is the icon), Haiku parts in it
ICONS = [
	("settings", "distro/settings/Settings.rdef", '0, "BEOS:ICON"', None),
	("screen", "distro/rest/src/preferences/screen/Screen.rdef", "vector_icon", None),
	("personalization", "distro/settings/personalization_icon.inc", None, None),
	("terminal", "distro/rest/src/apps/terminal/Terminal.rdef", "vector_icon", None),
	("activitymonitor", "distro/rest/src/apps/activitymonitor/ActivityMonitor.rdef",
		"vector_icon", None),
	("screensaver", "distro/rest/src/preferences/screensaver/ScreenSaver.rdef",
		"vector_icon", None),
	("screenshot", "distro/desktop/src/apps/screenshot/ScreenshotApp.rdef",
		"vector_icon", None),
	("tv", "distro/rest/src/apps/tv/tv.rdef", "vector_icon", None),
	("soundrecorder", "distro/rest/src/apps/soundrecorder/SoundRecorder.rdef",
		"vector_icon", None),
	("showimage", "distro/rest/src/apps/showimage/ShowImage.rdef", "vector_icon", None),
	("serialconnect", "distro/rest/src/apps/serialconnect/SerialConnect.rdef",
		"vector_icon", None),
	("mediaconverter", "distro/rest/src/apps/mediaconverter/MediaConverter.rdef",
		"vector_icon", None),
	("patience", "distro/apps/patience/Patience.rdef", "vector_icon", None),
	("doubles", "distro/apps/doubles/Doubles.rdef", "vector_icon", None),
	("login", "distro/login/Login.rdef", "vector_icon",
		"the closed padlock (Action_Logout)"),
	("nvme-drive", "distro/desktop/src/kits/tracker/r5_nvme_drive_icon.h", None, None),
	("aomi", "distro/artwork/aomi-icon.hvif", None,
		"the WebPositive icon (surfer and globe)"),
	("writan", "distro/artwork/writan-icon.hvif", None, None),
	("sendan", "distro/artwork/sendan-icon.hvif", None, None),
	("appsolutely", "icons/hvif/appsolutely.hvif", None,
		"the green check of HaikuDepot"),
	("appsolutely-installed", "icons/hvif/appsolutely-installed.hvif", None, None),
]


def _load(name, path):
	spec = importlib.util.spec_from_file_location(name, path)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


hvif = _load("measure_icons", ROOT / "docs/design/icon-perspective/measure_icons.py")


def read_icon(source, resource):
	path = ROOT / source
	if path.suffix == ".hvif":
		return path.read_bytes()
	if path.suffix in (".inc", ".h"):
		text = path.read_text(encoding="utf-8")
		body = re.search(r"\[\]\s*=\s*\{(.*?)\};", text, re.S).group(1)
		data = bytes(int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", body))
	else:
		found = [data for ident, data in hvif.vector_icons(path) if ident == resource]
		if len(found) != 1:
			sys.exit(f"export-icons: {source}: {len(found)} resources {resource!r}")
		data = found[0]
	if data[:4] != b"ncif":
		sys.exit(f"export-icons: {source}: not HVIF")
	return data


# --- SVG ---------------------------------------------------------------------

LOD_SCALE = 1.0
JOINS = {0: "miter", 1: "miter", 2: "round", 3: "bevel", 4: "miter"}
CAPS = {0: "butt", 1: "square", 2: "round"}


def number(value):
	text = f"{value:.3f}".rstrip("0").rstrip(".")
	return "0" if text in ("-0", "") else text


def colour(rgba):
	return "#%02x%02x%02x" % tuple(rgba[:3]), rgba[3] / 255.0


def visible(shape):
	lo, hi = shape["lod"]
	return lo <= LOD_SCALE < hi or (hi >= 3.99 and LOD_SCALE >= lo)


def path_data(icon, shape, index):
	path = icon["paths"][index]
	points = path["points"]
	if not points:
		return ""
	move = lambda p: hvif.transform_point(p, shape)
	out = ["M%s %s" % tuple(map(number, move(points[0][0])))]
	for p0, c0, c1, p1 in hvif.segments(path):
		if hvif.is_straight(p0, c0, c1, p1):
			out.append("L%s %s" % tuple(map(number, move(p1))))
		else:
			out.append("C" + " ".join(number(v) for p in (c0, c1, p1) for v in move(p)))
	if path["closed"]:
		out.append("Z")
	return "".join(out)


def paint(style, shape, gid, defs):
	stops = style["stops"]
	if "gradient" not in style:
		rgb, alpha = colour(stops[0][1])
		return rgb, alpha
	m, persp, sm = hvif.shape_transform(shape)
	total = hvif.multiply(hvif.multiply(style["matrix"], m), sm)
	matrix = "matrix(%s)" % " ".join(number(v) for v in total)
	stop_xml = []
	for offset, rgba in sorted(stops):
		rgb, alpha = colour(rgba)
		opacity = "" if alpha == 1 else f' stop-opacity="{number(alpha)}"'
		stop_xml.append(f'<stop offset="{number(offset / 255)}" stop-color="{rgb}"{opacity}/>')
	if style["gradient"] == 0:
		head = (f'<linearGradient id="{gid}" gradientUnits="userSpaceOnUse" '
			f'x1="-64" y1="0" x2="64" y2="0" gradientTransform="{matrix}">')
		tail = "</linearGradient>"
	else:
		head = (f'<radialGradient id="{gid}" gradientUnits="userSpaceOnUse" '
			f'cx="0" cy="0" r="64" gradientTransform="{matrix}">')
		tail = "</radialGradient>"
	defs.append(head + "".join(stop_xml) + tail)
	return f"url(#{gid})", 1.0


def to_svg(name, data):
	icon = hvif.parse(data)
	defs = []
	body = []
	for number_, shape in enumerate(icon["shapes"]):
		if not visible(shape) or shape["style"] >= len(icon["styles"]):
			continue
		d = "".join(path_data(icon, shape, i) for i in shape["paths"]
			if i < len(icon["paths"]))
		if not d:
			continue
		fill, alpha = paint(icon["styles"][shape["style"]], shape, f"g{number_}", defs)
		scale = hvif._scale(shape)
		stroke = [t for t in shape["transformers"] if t[0] == "stroke"]
		contour = [t for t in shape["transformers"] if t[0] == "contour" and t[1] > 0]
		attrs = []
		if stroke:
			_, width, join, cap = stroke[0]
			attrs.append(f'fill="none" stroke="{fill}" stroke-width="{number(width * scale)}" '
				f'stroke-linejoin="{JOINS.get(join, "miter")}" '
				f'stroke-linecap="{CAPS.get(cap, "butt")}"')
		else:
			attrs.append(f'fill="{fill}"')
			if contour:
				attrs.append(f'stroke="{fill}" stroke-width="{number(contour[0][1] * scale)}" '
					'stroke-linejoin="round"')
		element = f'<path d="{d}" {" ".join(attrs)}/>'
		if alpha < 1:
			# one opacity for fill and stroke together, as the renderer
			# covers the grown area once
			element = f'<g opacity="{number(alpha)}">{element}</g>'
		body.append(element)
	return ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->\n"
		"<!-- SPDX-License-Identifier: MIT -->\n"
		f"<!-- R5 icon {name}, written by scripts/export-icons.py from "
		f"icons/hvif/{name}.hvif -->\n"
		'<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64" '
		'viewBox="0 0 64 64" fill-rule="nonzero">\n'
		+ ("<defs>" + "".join(defs) + "</defs>\n" if defs else "")
		+ "\n".join(body) + "\n</svg>\n")


# --- overview ----------------------------------------------------------------

def overview(icons):
	from PIL import Image, ImageDraw, ImageFont

	width, height = 1600, 900
	columns, side = 7, 128
	image = Image.new("RGB", (width, height))
	draw = ImageDraw.Draw(image)
	top, bottom = (246, 248, 251), (222, 228, 236)
	for y in range(height):
		t = y / (height - 1)
		draw.line([(0, y), (width, y)], fill=tuple(
			round(a + (b - a) * t) for a, b in zip(top, bottom)))
	bold = ImageFont.truetype(str(ROOT / "distro/fonts/manrope/manrope-bold.ttf"), 44)
	regular = ImageFont.truetype(str(ROOT / "distro/fonts/manrope/manrope-regular.ttf"), 19)
	draw.text((width / 2, 74), "R5 Operating System", font=bold, fill=(30, 34, 42),
		anchor="mm")
	rows = (len(icons) + columns - 1) // columns
	cell_w, cell_h = 200, 214
	x0 = (width - columns * cell_w) / 2
	y0 = 140 + (height - 140 - 30 - rows * cell_h) / 2
	for index, (label, data) in enumerate(icons):
		row, column = divmod(index, columns)
		in_row = min(columns, len(icons) - row * columns)
		x = x0 + (columns - in_row) * cell_w / 2 + column * cell_w
		y = y0 + row * cell_h
		picture = hvif.render(hvif.parse(data), side)
		image.paste(picture, (round(x + (cell_w - side) / 2), round(y)), picture)
		draw.text((x + cell_w / 2, y + side + 26), label, font=regular,
			fill=(70, 78, 92), anchor="mm")
	return image


LABELS = {
	"settings": "Settings", "screen": "Screen", "personalization": "Personalization",
	"terminal": "Terminal", "activitymonitor": "ActivityMonitor",
	"screensaver": "ScreenSaver", "screenshot": "Screenshot", "tv": "TV",
	"soundrecorder": "SoundRecorder", "showimage": "ShowImage",
	"serialconnect": "SerialConnect", "mediaconverter": "MediaConverter",
	"patience": "Patience", "doubles": "Doubles", "login": "Login",
	"nvme-drive": "NVMe drive", "aomi": "Aomi", "writan": "Writan",
	"sendan": "Sendan", "appsolutely": "Appsolutely",
	"appsolutely-installed": "Installed",
}


def main():
	parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
	parser.add_argument("--check", action="store_true",
		help="fail when icons/hvif or icons/svg differs from the sources")
	parser.add_argument("--overview", action="store_true",
		help="also write icons/overview.png (needs Pillow)")
	args = parser.parse_args()

	stale = []
	icons = []
	for name, source, resource, _ in ICONS:
		data = read_icon(source, resource)
		icons.append((LABELS[name], data))
		for path, content in ((OUT / "hvif" / f"{name}.hvif", data),
				(OUT / "svg" / f"{name}.svg", to_svg(name, data).encode())):
			old = path.read_bytes() if path.exists() else None
			if old == content:
				continue
			if args.check:
				stale.append(path.relative_to(ROOT).as_posix())
				continue
			path.parent.mkdir(parents=True, exist_ok=True)
			path.write_bytes(content)
			print("wrote", path.relative_to(ROOT).as_posix())
	known = {f"{name}.{kind}" for name, *_ in ICONS for kind in ("hvif", "svg")}
	for kind in ("hvif", "svg"):
		for path in sorted((OUT / kind).glob(f"*.{kind}")):
			if path.name not in known:
				stale.append(path.relative_to(ROOT).as_posix() + " (not in ICONS)")
	if stale:
		print("export-icons: out of date, run scripts/export-icons.py:", file=sys.stderr)
		for path in stale:
			print("  " + path, file=sys.stderr)
		return 1
	if args.overview:
		overview(icons).save(OUT / "overview.png", optimize=True)
		print("wrote icons/overview.png")
	return 0


if __name__ == "__main__":
	sys.exit(main())
