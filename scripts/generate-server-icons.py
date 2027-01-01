#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate the icons of the servers and daemons (docs/ICONS.md, "The servers
and daemons").

Each is the server of print_server and power_daemon with an object of its own
in front (owner, 23 Dec 2026, docs/design/ICON-PERSPECTIVE.md, section 34):

	app_server          Haiku's three blocks
	input_server        Haiku's mouse
	launch_daemon       a green start sign
	mail_daemon         an envelope
	media_server        a note
	media_addon_server  a piece of a jigsaw puzzle
	midi_server         a keyboard with piano keys
	net_server          Haiku's globe
	registrar           a list with check marks
	syslog_daemon       a page of the log
	debug_server        a ladybug
	mount_server        a USB stick
	bluetooth_server    the board of the Bluetooth program
	keystore_server     Haiku's padlock
	notification_server a notification with a red mark
	dns_resolver_server a signpost
	nfs4_idmapper_server a name card
	airplay_server      the AirPlay sign of the Deskbar on a purple board
	cast_server         a television
	input_agent         two keys
	osd_server          a volume level
	r5_thumbnailer      four small pictures
	sudo_server         a shield with a check mark
	r5_vbox_clip        a clipboard

package_daemon and power_daemon are in scripts/generate-computer-icons.py.

    python scripts/generate-server-icons.py           write the files
    python scripts/generate-server-icons.py --check   compare, status 1 if one differs
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent


def _load(name, file):
	spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)
	return module


computer = _load("computer_icons", "generate-computer-icons.py")
packages, modern, floor = computer.packages, computer.modern, computer.floor
programs = _load("program_icons", "generate-program-icons.py")
prints = _load("print_icons", "generate-print-icons.py")
info, old, solid, linear = computer.info, computer.old, computer.solid, computer.linear
_mix, _box, WHITE, SHADE = computer._mix, computer._box, computer.WHITE, computer.SHADE
IDENTITY, tube = floor.IDENTITY, modern._tube

LOCK, KEYSTORE_SHAPES = range(18, 27), 27	# in Haiku's icon, after the hand
PAPER, GREY = (250, 251, 253), (130, 142, 162)
LINE = 2.0


def with_server(thing: bytes, place: tuple, at=IDENTITY) -> bytes:
	"""`thing` in front of the server; `place` fits both in the 64 grid."""
	both = floor.icon((), [(floor.icon(computer._server()), IDENTITY), (thing, at)])
	return floor.icon((), [(both, floor.scaled(*place))])


def solids(front, width: float, depth: float, shapes) -> bytes:
	"""Standing slabs that read as one piece. A shape is a convex polygon, x to
	the right and h up, and its colour."""
	fl = floor.Floor(front)
	lines, sides, fronts = [], [], []
	for polygon, colour in shapes:
		face, back = ([fl.p(width - x, v, h) for x, h in polygon] for v in (0, depth))
		whole = floor.hull(face + back)
		lines.append((floor.grow(whole, LINE), floor.BLACK))
		sides.append((whole, solid(_mix(colour, SHADE, 0.35))))
		fronts.append((face, linear(face, _mix(colour, WHITE, 0.45), colour)))
	return floor.icon(lines + sides + fronts)


def ellipse(x, y, a, b, count=20):
	return [(x + a * math.cos(2 * math.pi * i / count), y + b * math.sin(2 * math.pi * i / count))
		for i in range(count)]


def card(width, height, depth):
	"""A white card that stands on the floor; at(x, y) is a point of its front."""
	fl = floor.Floor((49, 62))
	return _box(fl, (0, width, 0, depth, 0, height), PAPER), lambda x, y: fl.p(
		width * (1 - x), 0, height * (1 - y))


def _row(at, x0, y0, x1, y1, colour):
	return ([at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)], solid(colour))


def app_server() -> bytes:
	program = packages._icon_bytes(info.haiku_text(packages.HAIKU_MIME_DB + packages.PROGRAM))
	count = packages.PROGRAM_SHAPES
	blocks = floor.restroked(floor.subset(program, range(1, count), count), packages.BLOCK_LINES)
	return with_server(blocks, (1.048, -4.52, -4.49), floor.scaled(0.62, 24.5, 25))


def input_server() -> bytes:
	return with_server(computer.haiku_mouse(), (1.084, -5.68, -4.65), floor.scaled(0.66, 21, 24))


def launch_daemon() -> bytes:
	return with_server(solids((47, 60), 22, 4, [([(2, 0), (22, 12.5), (2, 25)], (70, 200, 90))]),
		(1.084, -5.37, -4.65))


def mail_daemon() -> bytes:
	parts, at = card(27, 19, 3)
	parts += [([at(0.03, 0.03), at(0.97, 0.03), at(0.5, 0.62)], solid((206, 216, 232))),
		(tube([at(0.03, 0.04), at(0.5, 0.62), at(0.97, 0.04)], 2.2), floor.BLACK)]
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


def media_server() -> bytes:
	colour = (250, 130, 40)
	return with_server(solids((47, 60), 21, 4, [
		([(8.4, 5), (12, 5), (12, 27), (8.4, 27)], colour),
		([(8.4, 27), (8.4, 20), (19, 14.5), (20.5, 18.5), (12, 27)], colour),
		(ellipse(6, 5, 6, 4.6), colour)]), (1.084, -5.37, -4.65))


def media_addon_server() -> bytes:
	"""The puzzle piece is one outline that is not convex, so its line and its
	sides are drawn edge by edge."""
	fl, colour, depth = floor.Floor((47, 60)), (150, 90, 220), 4

	def knob(x, y, start, end, count=10):
		angles = (math.radians(start + (end - start) * i / count) for i in range(count + 1))
		return [(x + 4.2 * math.cos(a), y + 4.2 * math.sin(a)) for a in angles]

	outline = [(0, 0), (19, 0), *knob(21.5, 9.5, -127, 127), (19, 19),
		*knob(9.5, 21.5, -37, 217), (0, 19)]
	face, back = ([fl.p(25 - x, v, h) for x, h in outline] for v in (0, depth))
	count = len(outline)
	sides = [[face[i], face[(i + 1) % count], back[(i + 1) % count], back[i]]
		for i in range(count)]
	sides = [side for side in sides if abs(sum(side[i - 1][0] * side[i][1]
		- side[i][0] * side[i - 1][1] for i in range(4))) > 0.01]
	parts = [(face, floor.BLACK, 4), (back, floor.BLACK, 4)]
	parts += [(back, solid(_mix(colour, SHADE, 0.35)))]
	parts += [(side, solid(_mix(colour, SHADE, 0.35))) for side in sides]
	parts.append((face, linear(face, _mix(colour, WHITE, 0.45), colour)))
	return with_server(floor.icon(parts), (1.084, -5.37, -4.65))


def midi_server() -> bytes:
	fl = floor.Floor((44, 60))
	W, L, T, KEYS = 36, 15, 3.4, 7
	parts = _box(fl, (0, W, 0, L, 0, T), (70, 76, 90))
	width = (W - 3) / KEYS
	for i in range(KEYS):
		u = 1.5 + i * width
		parts.append((info._flat(fl, u, 1.2, u + width * 0.86, L - 3, T), solid((250, 252, 255))))
	for i in (0, 1, 3, 4, 5):
		u = 1.5 + (i + 0.72) * width
		parts.append((info._flat(fl, u, 5.4, u + width * 0.5, L - 3, T), solid((24, 28, 36))))
	return with_server(floor.icon(parts), (1.084, -5.37, -4.65))


def net_server() -> bytes:
	globe, at = modern.globe(0.66, 43.5, 44)
	return with_server(globe, (1.084, -5.37, -4.65), at)


def registrar() -> bytes:
	parts, at = card(21, 27, 2.4)
	for y in (0.16, 0.42, 0.68):
		parts += [(tube([at(0.12, y + 0.07), at(0.2, y + 0.14), at(0.34, y - 0.01)], 2.2),
			solid((40, 170, 80))), _row(at, 0.45, y + 0.02, 0.88, y + 0.12, GREY)]
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


def syslog_daemon() -> bytes:
	parts, at = card(21, 27, 2.4)
	for i, (x, colour) in enumerate(((0.8, GREY), (0.62, GREY), (0.86, (226, 60, 60)),
			(0.7, GREY), (0.84, GREY), (0.5, GREY))):
		parts.append(_row(at, 0.13, 0.1 + 0.15 * i, x, 0.175 + 0.15 * i, colour))
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


def debug_server() -> bytes:
	front, width = (46, 59), 24
	fl = floor.Floor(front)

	def at(x, h):
		return fl.p(width - x, 0, h)

	legs = [(tube([at(12 + side * 7, h), at(12 + side * 13.5, end)], 2.6), floor.BLACK)
		for side in (-1, 1) for h, end in ((5, 2), (11, 11), (17, 20))]
	body = solids(front, width, 3, [(ellipse(12, 22, 5, 4.4), (70, 76, 90)),
		(ellipse(12, 11, 9, 11, 24), (226, 44, 44))])
	marks = [(tube([at(12, 1), at(12, 21)], 1.8), floor.BLACK)]
	marks += [([at(*point) for point in ellipse(x, h, 2, 2.2, 12)], floor.BLACK)
		for x in (7.4, 16.6) for h in (7, 14.5)]
	return with_server(floor.icon((), [(floor.icon(legs), IDENTITY), (body, IDENTITY),
		(floor.icon(marks), IDENTITY)]), (1.084, -5.37, -4.65))


def mount_server() -> bytes:
	return with_server(modern.usb_stick((42, 61), 1.35), (1.072, -6.81, -4.58))


def bluetooth_server() -> bytes:
	board = programs.bluetooth(line=3)			# made smaller, and its line with it
	count = len(floor._Hvif(board).shapes)
	return with_server(floor.subset(board, range(1, count), count), (1.084, -5.37, -4.65),
		floor.scaled(0.6, 23.5, 25))


def keystore_server() -> bytes:
	lock = floor.subset(modern.haiku_icon("haiku/src/servers/keystore/keystore_server.rdef"),
		LOCK, KEYSTORE_SHAPES)
	return with_server(floor.restroked(lock, {0: 6, 7: 6}), (1.081, -5.26, -4.64),
		floor.scaled(0.86, 17, 20))


def notification_server() -> bytes:
	parts, at = card(29, 19, 3)
	line, program = prints.NORMAL
	picture = [at(0.17, 0.2), at(0.42, 0.2), at(0.42, 0.8), at(0.17, 0.8)]
	parts += [_row(at, 0, 0, 0.08, 1, line), (picture, linear(picture, *program)),
		_row(at, 0.5, 0.24, 0.92, 0.42, prints.TITLE), _row(at, 0.5, 0.58, 0.8, 0.74, prints.TEXT)]
	(x, y), radius = at(0.95, 0.02), 7
	mark = ellipse(x, y, radius, radius, 32)
	parts += [(ellipse(x, y, radius + 2.2, radius + 2.2, 32), floor.BLACK),
		(mark, linear(mark, *prints.MARK)),
		([(x - 1.5, y - 4.7), (x + 1.5, y - 4.7), (x + 1, y + 1.1), (x - 1, y + 1.1)],
			solid(WHITE)),
		(ellipse(x, y + 3.5, 1.4, 1.4, 14), solid(WHITE))]
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


def dns_resolver_server() -> bytes:
	blue, green = (40, 120, 225), (60, 180, 90)
	return with_server(solids((47, 60), 25, 3, [
		([(11, 0), (14, 0), (14, 31), (11, 31)], (170, 178, 192)),
		([(2, 20), (21, 20), (25.5, 24), (21, 28), (2, 28)], blue),
		([(23, 9), (4, 9), (-0.5, 13), (4, 17), (23, 17)], green)]), (1.084, -5.37, -4.65))


def nfs4_idmapper_server() -> bytes:
	parts, at = card(30, 20, 3)
	orange, line = (250, 150, 40), prints.NORMAL[0]

	def round_part(x, y, a, b, start=0.0):
		steps = (start + (2 * math.pi - start) * i / 18 for i in range(19))
		return [at(x + a * math.cos(t), y + b * math.sin(t)) for t in steps]

	parts += [_row(at, 0, 0, 1, 0.2, line),
		(round_part(0.27, 0.48, 0.1, 0.145), solid(orange)),				# the head
		(round_part(0.27, 0.9, 0.19, 0.24, math.pi), solid(orange)),		# the shoulders
		_row(at, 0.54, 0.36, 0.92, 0.47, prints.TITLE)]
	parts += [_row(at, 0.54, y, x, y + 0.1, GREY) for x, y in ((0.84, 0.58), (0.9, 0.78))]
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


def _front(width):
	"""A point of the front of solids((47, 60), width, …)."""
	fl = floor.Floor((47, 60))
	return lambda x, h: fl.p(width - x, 0, h)


def _with(thing: bytes, parts) -> bytes:
	return floor.icon((), [(thing, IDENTITY), (floor.icon(parts), IDENTITY)])


def airplay_server() -> bytes:
	side, corner = 25, 6
	board = [(x + corner * math.cos(math.radians(start + 18 * i)),
			y + corner * math.sin(math.radians(start + 18 * i)))
		for x, y, start in ((side - corner, side - corner, 0), (corner, side - corner, 90),
			(corner, corner, 180), (side - corner, corner, 270)) for i in range(6)]
	front = _front(side)

	def glyph(*points):		# R5_GLYPH_AIRPLAY of libr5icons, on its grid of 24
		return [front(1.4 + 0.93 * x, 1 + 0.93 * (24 - y)) for x, y in points]

	sign = [(tube(glyph((6, 17), (3, 17), (3, 4), (21, 4), (21, 17), (18, 17)), 2.6), solid(WHITE)),
		(glyph((12, 13.5), (18, 21), (6, 21)), solid(WHITE))]
	return with_server(_with(solids((47, 60), side, 3.4, [(board, (130, 80, 225))]), sign),
		(1.084, -5.37, -4.65))


def cast_server() -> bytes:
	width, dark = 31, (52, 58, 72)
	front = _front(width)
	parts = [([(6, 0), (11, 0), (11, 4), (6, 4)], dark), ([(20, 0), (25, 0), (25, 4), (20, 4)], dark),
		([(0, 3), (width, 3), (width, 23), (0, 23)], dark)]
	picture = [front(x, h) for x, h in ((2.2, 5.2), (width - 2.2, 5.2), (width - 2.2, 20.8),
		(2.2, 20.8))]
	return with_server(_with(solids((47, 60), width, 3, parts),
		[(picture, linear(picture, (120, 200, 255), (40, 110, 225)))]), (1.048, -4.13, -4.48))


def _key(fl, u, v, colour):
	"""A key cap: the top is smaller than the foot."""
	size, height, inset = 17, 7, 2.6
	foot = [fl.p(u + x, v + y, 0) for x, y in ((0, 0), (size, 0), (size, size), (0, size))]
	far = size - inset
	top = [fl.p(u + x, v + y, height) for x, y in ((inset, inset), (far, inset), (far, far),
		(inset, far))]
	whole = floor.hull(foot + top)
	return [(floor.grow(whole, LINE + 0.2), floor.BLACK), (whole, solid(_mix(colour, SHADE, 0.28))),
		([foot[0], foot[1], top[1], top[0]], solid(_mix(colour, SHADE, 0.1))),
		(top, linear(top, WHITE, colour))]


def input_agent() -> bytes:
	fl = floor.Floor((41, 61))
	parts = _key(fl, 15, 3, (222, 227, 236)) + _key(fl, -3, 3, (90, 160, 250))

	def letter(*points):		# on the top of the left key
		return [fl.p(32 - 17 * x, 20 - 17 * y, 7) for x, y in points]

	parts += [(tube(letter((0.26, 0.78), (0.5, 0.24), (0.74, 0.78)), 2.2), floor.BLACK),
		(tube(letter((0.35, 0.6), (0.65, 0.6)), 1.9), floor.BLACK)]
	return with_server(floor.icon(parts), (1.08, -5.23, -4.64))


def osd_server() -> bytes:
	parts, at = card(30, 15, 3)
	speaker = [at(x, y) for x, y in ((0.08, 0.4), (0.17, 0.4), (0.29, 0.16), (0.29, 0.86),
		(0.17, 0.62), (0.08, 0.62))]
	parts += [(speaker, solid((40, 46, 60))), _row(at, 0.42, 0.4, 0.92, 0.62, (186, 194, 208)),
		_row(at, 0.42, 0.4, 0.76, 0.62, (40, 120, 225))]
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


def r5_thumbnailer() -> bytes:
	parts, at = card(27, 25, 3)

	def photo(*points):
		return [at(0.1 + 0.36 * x, 0.1 + 0.36 * y) for x, y in points]

	parts += [_row(at, 0.1, 0.1, 0.46, 0.46, (120, 195, 250)),
		(photo(*ellipse(0.74, 0.26, 0.1, 0.14, 16)), solid((255, 215, 60))),
		(photo((0, 1), (0, 0.72), (0.34, 0.34), (0.66, 0.72), (0.8, 0.6), (1, 0.8), (1, 1)),
			solid((60, 170, 90)))]
	parts += [_row(at, x, y, x + 0.36, y + 0.36, colour) for x, y, colour in (
		(0.54, 0.1, (250, 150, 40)), (0.1, 0.54, (150, 90, 220)), (0.54, 0.54, (230, 70, 80)))]
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


def sudo_server() -> bytes:
	blue, front = (60, 130, 235), _front(24)
	right = [(12, 28), (24, 24), (24, 13), (20, 6), (12, 0)]
	left = [(4, 6), (0, 13), (0, 24)]
	mark = [([front(*point) for point in right], solid(_mix(blue, SHADE, 0.14))),
		(tube([front(6, 14), front(10.6, 9), front(18, 20)], 3.4), solid(WHITE))]
	return with_server(_with(solids((47, 60), 24, 3.4, [(right + left, blue)]), mark),
		(1.084, -5.37, -4.65))


def r5_vbox_clip() -> bytes:
	fl, width, height = floor.Floor((49, 62)), 22, 28
	parts = _box(fl, (0, width, 0, 2.6, 0, height), (176, 120, 70))

	def at(x, y):
		return fl.p(width * (1 - x), 0, height * (1 - y))

	parts.append(_row(at, 0.1, 0.12, 0.9, 0.93, PAPER))
	parts += [_row(at, 0.22, y, x, y + 0.075, GREY)
		for y, x in ((0.32, 0.78), (0.48, 0.66), (0.64, 0.78), (0.78, 0.55))]
	clip = [at(0.27, -0.05), at(0.73, -0.05), at(0.73, 0.17), at(0.27, 0.17)]
	parts += [(clip, floor.BLACK), (clip, floor.BLACK, 4),
		_row(at, 0.32, -0.01, 0.68, 0.13, (186, 194, 208))]
	return with_server(floor.icon(parts), (1.048, -4.13, -4.48))


# --- writing ----------------------------------------------------------------------

DESKTOP, REST, MEDIA, SMB = (f"distro/{tree}/src/servers/"
	for tree in ("desktop", "rest", "media", "smb"))
ADD_ONS = "distro/rest/src/add-ons/kernel/"
# the icon, R5's rdef, whether shapes of Haiku's are in it, the object
ICONS = (
	(app_server, DESKTOP + "app/app_server.rdef", True, "Haiku's three blocks"),
	(input_server, REST + "input/input_server.rdef", True, "Haiku's mouse"),
	(launch_daemon, REST + "launch/LaunchDaemon.rdef", False, "a start sign"),
	(mail_daemon, REST + "mail/mail_daemon.rdef", False, "an envelope"),
	(media_server, MEDIA + "media/media_server.rdef", False, "a note"),
	(media_addon_server, MEDIA + "media_addon/media_addon_server.rdef", False, "a puzzle piece"),
	(midi_server, MEDIA + "midi/midi_server.rdef", False, "piano keys"),
	(net_server, REST + "net/net_server.rdef", True, "Haiku's globe"),
	(registrar, DESKTOP + "registrar/registrar.rdef", False, "a list"),
	(syslog_daemon, REST + "syslog_daemon/SyslogDaemon.rdef", False, "a page of the log"),
	(debug_server, REST + "debug/debug_server.rdef", False, "a ladybug"),
	(mount_server, SMB + "mount/mount_server.rdef", False, "a USB stick"),
	(bluetooth_server, "distro/bluetooth/server/bluetooth_server.rdef", False,
		"the Bluetooth board"),
	(keystore_server, "distro/keystore/keystore_server.rdef", True, "Haiku's padlock"),
	(notification_server, REST + "notification/notification_server.rdef", False,
		"a notification"),
	(dns_resolver_server, ADD_ONS + "network/dns_resolver/server/dns_resolver_server.rdef", False,
		"a signpost"),
	(nfs4_idmapper_server, ADD_ONS + "file_systems/nfs4/idmapper/nfs4_idmapper_server.rdef",
		False, "a name card"),
	(airplay_server, "distro/airplay/AirPlayServer.rdef", False, "the AirPlay sign"),
	(cast_server, "distro/cast/CastServer.rdef", False, "a television"),
	(input_agent, REST + "input/InputAgent.rdef", False, "two keys"),
	(osd_server, REST + "osd/osd_server.rdef", False, "a volume level"),
	(r5_thumbnailer, "distro/icons/thumbnailer/Thumbnailer.rdef", False, "four small pictures"),
	(sudo_server, "distro/sudo/SudoServer.rdef", False, "a shield"),
	(r5_vbox_clip, "distro/vboxclip/VBoxClip.rdef", False, "a clipboard"),
)


def main() -> int:
	check = "--check" in sys.argv[1:]
	status = 0
	for make, file, haiku_shapes, what in ICONS:
		path = ROOT / file
		text = modern.wanted_text(path, "haiku/" + file.split("/", 2)[-1], make(),
			(modern.HAIKU,) if haiku_shapes else (), "A server with " + what,
			script=pathlib.Path(__file__).name, day="23 Dec 2026")
		live = path.read_text(encoding="utf-8") if path.is_file() else ""
		name = path.relative_to(ROOT).as_posix()
		if check:
			print(f"{name}: " + ("current" if live == text
				else f"differs; run scripts/{pathlib.Path(__file__).name}"))
			status |= live != text
			continue
		path.parent.mkdir(parents=True, exist_ok=True)
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{name}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
