#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of Notifications, the printers and the print servers.

Haiku's are a loose horn, a round gray printer, and that printer with a tower
computer. Chosen by the owner on 23 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 28):

	N4  Notifications: two notifications with a red mark
	P6  printers: a page that comes out of a slot
	S9  print servers: a server of three layers with that page

They are drawn on Haiku's floor axes with scripts/floor_icon.py. PDFWriter
keeps its red PDF label.

	python3 scripts/generate-print-icons.py          write the icons
	python3 scripts/generate-print-icons.py --check  fail when one differs

Each program icon is the vector_icon of a copy of its Haiku rdef under
distro/rest/src/. The printer is also Tracker's picture of a printer
(TrackerIcons.rdef), Sendan's Print button (MailIcons.rdef) and the icon of
the printer drivers.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent

_spec = importlib.util.spec_from_file_location("modern_icons", SCRIPTS / "generate-modern-icons.py")
modern = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(modern)
floor = modern.floor
solid, linear, BLACK, SHADOW = floor.solid, floor.linear, floor.BLACK, floor.SHADOW

MADE = {"script": pathlib.Path(__file__).name, "day": "23 Dec 2026"}

WHITE = (255, 255, 255)
CARD = (WHITE, (240, 244, 249))
CARD_L, CARD_R = (246, 249, 253), (150, 160, 176)
TITLE, TEXT = (62, 70, 86), (156, 168, 186)
# The line and the program icon of each notification
NORMAL = ((30, 122, 232), ((255, 214, 70), (250, 160, 20)))
IMPORTANT = ((226, 52, 52), ((150, 226, 130), (52, 166, 70)))
MARK = ((255, 120, 100), (214, 24, 30))

DEVICE = ((96, 104, 120), (56, 62, 74))
DEVICE_L, DEVICE_R = (70, 78, 92), (32, 36, 45)
SLOT, GROOVE, LIGHT = (16, 18, 23), (22, 25, 31), (82, 214, 92)
PAGE = (WHITE, (226, 233, 243))
LINES = (130, 142, 160)
SKY, HILL = ((120, 196, 255), (36, 124, 226)), (80, 186, 80)
LINE = 2.1
# Both icons are made smaller at the end, and their black line with them. These
# widths give a line R5 draws dark at 32 pixels.
CARD_LINE, SERVER_LINE = 2.5, 2.5

PDF_LABEL = 3					# the last shapes of PDFWriter's icon


def circle(x, y, r, n=40):
	return modern.old.circle(x, y, r, n)


def inside(corners):
	"""A function that gives the piece x0, y0, x1, y1 (0 to 1, y down) of the
	quadrangle `corners`, from the upper left, clockwise."""
	def at(x, y):
		return tuple((1 - y) * ((1 - x) * a + x * b) + y * ((1 - x) * d + x * c)
			for a, b, c, d in zip(*corners))

	def piece(x0, y0, x1, y1):
		return [at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)]

	piece.at = at
	return piece


# --- Notifications ----------------------------------------------------------------

def notifications() -> bytes:
	fl = floor.Floor((41.0, 57.0))
	W, T = 40.0, 3.4
	cards = ((0, W, 13, 13 + T, 12, 34, IMPORTANT), (0, W, 0, T, 0, 22, NORMAL))
	parts = [(fl.cast(modern.corners((0, W, 0, T, 0, 22), (0, W, 13, 13 + T, 0, 24))), SHADOW)]
	for *box, (line, program) in cards:
		parts += modern.lined_box(fl, box, CARD, CARD_L, CARD_R, CARD_LINE)
		v, h0, h1 = box[2], box[4], box[5]
		piece = inside(fl.face([(W, v, h1), (0, v, h1), (0, v, h0), (W, v, h0)]))
		picture = piece(0.17, 0.2, 0.4, 0.8)
		parts += [(piece(0, 0, 0.075, 1), solid(line)), (picture, linear(picture, *program)),
			(piece(0.48, 0.24, 0.92, 0.42), solid(TITLE)),
			(piece(0.48, 0.58, 0.8, 0.74), solid(TEXT))]
	x, y, r = 52.0, 12.0, 9.0
	mark = circle(x, y, r)
	parts += [(circle(x, y, r + CARD_LINE), BLACK), (mark, linear(mark, *MARK)),
		([(x - 1.53, y - 5.76), (x + 1.53, y - 5.76), (x + 1, y + 1.44), (x - 1, y + 1.44)],
			solid(WHITE)),
		(circle(x, y + 4.41, 1.62, 16), solid(WHITE))]
	return floor.icon((), [(floor.icon(parts), floor.scaled(0.904, 0.45, 8.88))])


# --- Printers ---------------------------------------------------------------------

def page_device(front, W, L, layers, layer_height, v, up, line=floor.OUTLINE,
		page_line=LINE) -> bytes:
	"""A device of `layers`, with a page standing `up` out of a slot at v."""
	fl = floor.Floor(front)
	H = layers * layer_height
	parts = [(fl.cast(modern.corners((0, W, 0, L, 0, H), (4, W - 4, v, v, 0, H + up))), SHADOW)]
	if line != floor.OUTLINE:
		# only round the whole device: between the layers it would cover the lights
		parts += modern.lined_box(fl, (0, W, 0, L, 0, H), DEVICE, DEVICE_L, DEVICE_R, line)
	for k in range(layers):
		z = k * layer_height
		parts += modern.lined_box(fl, (0, W, 0, L, z, z + layer_height), DEVICE, DEVICE_L, DEVICE_R)
		parts.append((fl.face([(W - 3, 0, z + 3.2), (W - 9, 0, z + 3.2), (W - 9, 0, z + 5.7),
			(W - 3, 0, z + 5.7)]), solid(LIGHT)))
		if layers > 1:
			parts.append((fl.face([(W - 13, 0, z + 3.6), (5, 0, z + 3.6), (5, 0, z + 5.4),
				(W - 13, 0, z + 5.4)]), solid(GROOVE)))
	parts.append((fl.face([(W - 3, v - 1, H), (3, v - 1, H), (3, v + 2, H), (W - 3, v + 2, H)]),
		solid(SLOT)))
	page = fl.face([(W - 5, v, H + up), (5, v, H + up), (5, v, H), (W - 5, v, H)])
	piece = inside(page)
	sky = piece(0.14, 0.5, 0.86, 0.86)
	parts += [(floor.grow(floor.hull(page), page_line), BLACK), (page, linear(page, *PAGE)),
		(sky, linear(sky, *SKY)),
		([piece.at(0.2, 0.86), piece.at(0.45, 0.62), piece.at(0.62, 0.86)], solid(HILL)),
		(piece(0.14, 0.14, 0.86, 0.21), solid(LINES)),
		(piece(0.14, 0.31, 0.6, 0.38), solid(LINES))]
	# the device in front of the page, over the lower end of the page's line
	edge = fl.face([(W - 3, v - 1.4, H), (3, v - 1.4, H), (3, v, H), (W - 3, v, H)])
	top = fl.face([(W, 0, H), (0, 0, H), (0, v - 1.4, H), (W, v - 1.4, H)])
	parts += [(edge, solid(SLOT)), (top, solid(DEVICE[1]))]
	return floor.icon(parts)


def printer() -> bytes:
	return floor.icon((), [(page_device((41.0, 57.0), 42.0, 17.0, 1, 9.0, 8.0, 30.0),
		floor.scaled(0.938, 3.99, 7.13))])


def print_server() -> bytes:
	return floor.icon((), [(page_device((38.0, 60.0), 36.0, 20.0, 3, 7.6, 9.0, 22.0,
		SERVER_LINE, SERVER_LINE),
		floor.scaled(0.884, 5.36, 7.19))])


def pdf_printer() -> bytes:
	"""The printer with the red label that PDFWriter's icon already has."""
	icon = modern.info.icon_bytes((ROOT / PDFWRITER).read_text(encoding="utf-8"))
	count = len(floor._Hvif(icon).shapes)
	label = floor.subset(icon, range(count - PDF_LABEL, count), count)
	return floor.icon((), [(printer(), floor.IDENTITY), (label, floor.IDENTITY)])


# --- writing ----------------------------------------------------------------------

PDFWRITER = "distro/print/pdfwriter/PDFWriter.rdef"
NOTIFICATIONS = "Two notifications with a red mark, in place of the horn"
PRINTER = "A page that comes out of a slot, in place of the round printer"
SERVER = "A server with a printed page, in place of the tower computer"
DRIVERS = "add-ons/print/drivers/"
# Copies of Haiku's rdefs in distro/rest/src
PROGRAMS = (
	("preferences/notifications/Notifications.rdef", notifications, NOTIFICATIONS),
	("servers/notification/notification_server.rdef", notifications, NOTIFICATIONS),
	("preferences/printers/Printers.rdef", printer, PRINTER),
	*((DRIVERS + driver, printer, PRINTER) for driver in ("canon_lips/lips3/Lips3.rdef",
		"canon_lips/lips4/Lips4.rdef", "gutenprint/Gutenprint.rdef", "pcl5/PCL5.rdef",
		"pcl6/PCL6.rdef", "postscript/PS.rdef", "preview/Preview.rdef")),
	("servers/print/print_server.rdef", print_server, SERVER),
	("servers/print_addon/print_addon_server.rdef", print_server, SERVER),
)
# Files with more pictures: the resource lines of the printer
PICTURES = {
	"distro/desktop/" + modern.TRACKER: ("resource(R_PrinterIcon) #'VICN' array {",
		"resource(R_GenericPrinterIcon) #'VICN' array {"),
	"distro/apps/sendan/MailIcons.rdef": ("resource(5, \"Print\") #'VICN' array {",),
}


def wanted_files() -> dict:
	files = {}
	for file, make, what in PROGRAMS:
		path = ROOT / "distro/rest/src" / file
		files[path] = modern.wanted_text(path, "haiku/src/" + file, make(), (), what, **MADE)
	path = ROOT / PDFWRITER
	files[path] = modern.wanted_text(path, PDFWRITER, pdf_printer(), (modern.HAIKU,),
		"R5's printer with the PDF label of Haiku's icon", **MADE)
	for file, heads in PICTURES.items():
		text = (ROOT / file).read_text(encoding="utf-8")
		for head in heads:
			text = modern.named_icon(text, head, printer(), (), PRINTER, **MADE)
		files[ROOT / file] = text
	return files


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for path, text in wanted_files().items():
		name = path.relative_to(ROOT).as_posix()
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		if check:
			print(f"{name}: " + ("current" if live == text else f"differs; run scripts/{MADE['script']}"))
			status |= live != text
			continue
		path.parent.mkdir(parents=True, exist_ok=True)
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{name}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
