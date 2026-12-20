#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the icons of the six programs that drew Haiku's CRT monitor.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 19): Terminal, ActivityMonitor, ProcessController, Pulse,
ScreenSaver and Screenshot get R5's flat screen (F1 of
scripts/generate-screen-icons.py) with their own picture on the glass:

	T1  Terminal: '>_' and three lines of text on a dark screen
	M1  ActivityMonitor, ProcessController and Pulse (one icon, as in
	    Haiku): a green trace over a grid on a dark screen
	S1  ScreenSaver: stars and 'Zz' on a dark screen
	C1  Screenshot (the program and the command line tool): white crop
	    corners on the blue screen with its wave

	python3 scripts/generate-crt-icons.py          write them
	python3 scripts/generate-crt-icons.py --check  fail when one differs

Each icon is the vector_icon of a copy of the program's Haiku rdef under
distro/ (the icon in an MIT snippet, the rest of the file unchanged); the
copy is made from origin/main's haiku/ file when it is not there yet.
Media's equalizer page shows Pulse's icon from its own copy, the resource
App_Pulse of distro/media/src/preferences/media/MediaPageIcons.rdef; that
resource gets M1 too.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import re
import subprocess
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent

_spec = importlib.util.spec_from_file_location("screen_icons", SCRIPTS / "generate-screen-icons.py")
screen = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(screen)
floor = screen.floor

DARK_GLASS = ((44, 50, 60), (14, 16, 20))
WHITE = (240, 244, 250)
GREY = (150, 158, 170)
GREEN = (120, 230, 40)
GRID = (60, 70, 60)
TRACE = [(40, 300), (150, 300), (190, 300), (215, 120), (245, 420), (275, 230),
	(300, 300), (472, 300)]


def _rect(at, x0, y0, x1, y1, colour):
	return (screen._rect(at, x0, y0, x1, y1), floor.solid(colour))


def _polyline(at, points, width, colour):
	"""Quads along a polyline in picture coordinates, `width` across."""
	parts = []
	for (x0, y0), (x1, y1) in zip(points, points[1:]):
		length = math.hypot(x1 - x0, y1 - y0)
		nx, ny = -(y1 - y0) / length * width / 2, (x1 - x0) / length * width / 2
		parts.append(([at(x0 + nx, y0 + ny), at(x1 + nx, y1 + ny), at(x1 - nx, y1 - ny),
			at(x0 - nx, y0 - ny)], floor.solid(colour)))
	return parts


def terminal(at, glass):
	x, y, s = 60, 90, 120
	parts = _polyline(at, [(x, y), (x + s * 0.45, y + s * 0.5), (x, y + s)], s * 0.22, WHITE)
	parts.append(_rect(at, x + s * 0.7, y + s * 0.85, x + s * 1.4, y + s * 1.05, WHITE))
	for k, x1 in enumerate((420, 330, 380)):
		parts.append(_rect(at, 60, 270 + k * 70, x1, 300 + k * 70, GREY))
	return parts


def monitor(at, glass):
	parts = [_rect(at, 0, y, 512, y + 6, GRID) for y in (128, 256, 384)]
	parts += [_rect(at, x, 0, x + 6, 512, GRID) for x in (128, 256, 384)]
	return parts + _polyline(at, TRACE, 36, GREEN)


def _zed(at, x, y, s):
	return _polyline(at, [(x, y), (x + s, y), (x, y + s), (x + s, y + s)], s * 0.2, WHITE)


def screensaver(at, glass):
	parts = [_rect(at, x - r, y - r, x + r, y + r, WHITE)
		for x, y, r in ((90, 120, 10), (400, 90, 8), (330, 380, 9), (120, 400, 7), (460, 300, 7))]
	return parts + _zed(at, 190, 250, 110) + _zed(at, 320, 150, 75)


def screenshot(at, glass):
	parts = []
	m, length, t = 70, 110, 22
	for cx, cy, dx, dy in ((m, m, 1, 1), (512 - m, m, -1, 1), (m, 512 - m, 1, -1),
			(512 - m, 512 - m, -1, -1)):
		parts.append(_rect(at, min(cx, cx + dx * length), min(cy, cy + dy * t),
			max(cx, cx + dx * length), max(cy, cy + dy * t), WHITE))
		parts.append(_rect(at, min(cx, cx + dx * t), min(cy, cy + dy * length),
			max(cx, cx + dx * t), max(cy, cy + dy * length), WHITE))
	return parts


ICONS = {
	"terminal": (lambda: screen.build_screen(DARK_GLASS, False, terminal),
		"Terminal: the flat screen with '>_' and lines of text"),
	"monitor": (lambda: screen.build_screen(DARK_GLASS, False, monitor),
		"the flat screen with a green trace over a grid"),
	"screensaver": (lambda: screen.build_screen(DARK_GLASS, False, screensaver),
		"ScreenSaver: the flat screen with stars and Zz"),
	"screenshot": (lambda: screen.build_screen(screen.GLASS, True, screenshot),
		"Screenshot: the flat screen with crop corners"),
}

# (copy under distro/, Haiku's file, icon)
FILES = [
	("distro/rest/src/apps/terminal/Terminal.rdef", "haiku/src/apps/terminal/Terminal.rdef", "terminal"),
	("distro/rest/src/apps/activitymonitor/ActivityMonitor.rdef",
		"haiku/src/apps/activitymonitor/ActivityMonitor.rdef", "monitor"),
	("distro/desktop/src/apps/processcontroller/ProcessController.rdef",
		"haiku/src/apps/processcontroller/ProcessController.rdef", "monitor"),
	("distro/rest/src/apps/pulse/Pulse.rdef", "haiku/src/apps/pulse/Pulse.rdef", "monitor"),
	("distro/rest/src/preferences/screensaver/ScreenSaver.rdef",
		"haiku/src/preferences/screensaver/ScreenSaver.rdef", "screensaver"),
	("distro/desktop/src/apps/screenshot/ScreenshotApp.rdef",
		"haiku/src/apps/screenshot/ScreenshotApp.rdef", "screenshot"),
	("distro/desktop/src/apps/screenshot/Screenshot.rdef",
		"haiku/src/apps/screenshot/Screenshot.rdef", "screenshot"),
]


def snippet(what: str) -> str:
	return ("// SPDX-SnippetBegin\n"
		"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
		"// SPDX-License-Identifier: MIT\n"
		f"// {what} (owner, 20 Dec 2026),\n"
		"// in place of Haiku's CRT monitor. Written by\n"
		"// scripts/generate-crt-icons.py; do not edit the bytes by hand.\n")


def wanted_text(copy: pathlib.Path, haiku: str, data: bytes, what: str) -> str:
	if copy.is_file():
		text = copy.read_text(encoding="utf-8")
	else:
		text = subprocess.run(["git", "-C", str(ROOT), "show", "origin/main:" + haiku],
			check=True, capture_output=True).stdout.decode("utf-8").replace("\r\n", "\n")
	block = snippet(what) + "resource vector_icon {\n" + floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n"
	return floor.replace_icon(text, block, copy.name)


MEDIA_ICONS = ROOT / "distro/media/src/preferences/media/MediaPageIcons.rdef"


def media_text(data: bytes) -> str:
	"""MediaPageIcons.rdef with its App_Pulse resource as M1."""
	text = MEDIA_ICONS.read_text(encoding="utf-8")
	block = (snippet("Media's equalizer page: Pulse's icon, the flat screen with a green trace")
		+ 'resource(5003, "App_Pulse") #\'VICN\' array {\n' + floor.quoted(data)
		+ "\n};\n// SPDX-SnippetEnd\n")
	new, count = re.subn(r'(?:^// SPDX-SnippetBegin\n)?(?:^//[^\n]*\n)*'
		r'^resource\(5003, "App_Pulse"\) #\'VICN\' array \{.*?^\};\n(?:^// SPDX-SnippetEnd\n)?',
		lambda _: block, text, count=1, flags=re.S | re.M)
	if count != 1:
		raise SystemExit(f"{MEDIA_ICONS.name}: no App_Pulse resource found")
	return new


def main() -> int:
	check = "--check" in sys.argv[1:]
	built = {name: (make(), what) for name, (make, what) in ICONS.items()}
	status = 0
	jobs = [(relative, wanted_text(ROOT / relative, haiku, built[name][0], built[name][1]),
		len(built[name][0])) for relative, haiku, name in FILES]
	jobs.append((MEDIA_ICONS.relative_to(ROOT).as_posix(), media_text(built["monitor"][0]),
		len(built["monitor"][0])))
	for relative, text, size in jobs:
		copy = ROOT / relative
		if check:
			live = copy.read_text(encoding="utf-8") if copy.is_file() else ""
			print(f"{relative}: {'current' if live == text else 'differs; run scripts/generate-crt-icons.py'}")
			status |= live != text
			continue
		copy.parent.mkdir(parents=True, exist_ok=True)
		copy.write_text(text, encoding="utf-8", newline="\n")
		print(f"{relative}: {size} bytes")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
