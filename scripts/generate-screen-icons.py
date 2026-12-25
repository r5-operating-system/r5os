#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the flat screen icon and the icons drawn from it.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 17): F1, a flat screen on a stand with a blue picture and a soft
wave, in place of Haiku's CRT monitor; F4, that screen with a window with
a yellow tab and colour swatches, for the Personalization category of
Settings in place of Haiku's Appearance glasses. Both are drawn like R5's
other program icons with scripts/floor_icon.py: Haiku's floor axes, the
black line round them, one shadow.

The Touch screen page of Settings (#5671; owner, 25 Dec 2026, "B" without
the wrench): that screen and a white hand with a black line, one finger on
a white ring on the glass.

	python3 scripts/generate-screen-icons.py          write them
	python3 scripts/generate-screen-icons.py --check  fail when one differs

F1 is the vector_icon of distro/rest/src/preferences/screen/Screen.rdef
(Haiku's Screen.rdef, copied; the icon in an MIT snippet). Settings,
Information, Device Manager and Workspaces show the Screen program's icon
by its signature, so they change with it. F4 is
distro/settings/personalization_icon.inc, the touch screen
distro/settings/touchscreen_icon.inc.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import subprocess
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
SCREEN_RDEF = ROOT / "distro/rest/src/preferences/screen/Screen.rdef"
HAIKU_SCREEN_RDEF = "haiku/src/preferences/screen/Screen.rdef"
PERSONALIZATION = ROOT / "distro/settings/personalization_icon.inc"
TOUCH_SCREEN = ROOT / "distro/settings/touchscreen_icon.inc"

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

FRONT = (43.0, 60.5)	# the floor point under the panel's front corner
# The panel is a little smaller than the sketch, so its upper left corner
# and the line round it stay inside the icon (owner, 20 Dec 2026).
W, H0, H1, D = 40.0, 12.0, 36.0, 2.6	# panel: across, bottom, top, thick
INSET = 1.8				# the glass inside the bezel
# The stand stands behind the panel, so in this perspective it would seem
# to the right of the screen's middle. Each part is moved along u until its
# middle is under the middle of the screen's lower edge, as the eye sees it
# (owner, 20 Dec 2026): a part v behind the face moves v * V.x / -U.x.
_SHIFT = (1 / 2 ** 0.5) / (2 / 5 ** 0.5)


def _centred(width, v0, v1):
	middle = W / 2 + (v0 + v1) / 2 * _SHIFT
	return (middle - width / 2, middle + width / 2, v0, v1)


FOOT = _centred(20.0, -4.0, 8.0) + (0.0, 1.6)
NECK = _centred(6.0, D, D + 2.5) + (1.6, H0 + 2)

PANEL_TOP = ((70, 76, 88), (30, 33, 40))
BEZEL = (20, 22, 26)
RIM = (110, 116, 128)		# the thin edge round the bezel's front
RIM_WIDTH = 0.6
PANEL_EDGE = (110, 116, 128)
STAND_TOP = ((236, 240, 246), (160, 168, 182))
STAND_LEFT = (130, 138, 152)
STAND_RIGHT = (104, 110, 124)
GLASS = ((60, 150, 255), (140, 190, 255))
WAVE = (40, 110, 230)
INK = (40, 40, 40)
PAPER = (250, 250, 252)
YELLOW = (255, 203, 0)
SWATCHES = ((0, 132, 255), (255, 184, 0), (230, 70, 70), (60, 170, 100), (150, 90, 210), (40, 44, 52))

# The hand of the Touch screen page: the ring on the glass, the tip of the
# finger in the icon (0..64), and the hand's outline from that tip.
TOUCH_AT = (215, 215)
TOUCH_TIP = (27.0, 31.0)
TOUCH_HAND_SIZE = 0.95
TOUCH_HAND = ((0, 0), (2.2, -1.2), (4.6, 0.2), (12.5, 11.5), (14, 10), (16.6, 10.6), (17.4, 12.4),
	(19.8, 12.2), (21.2, 14.2), (23.4, 14.6), (24.6, 17), (24.8, 23), (23.5, 28), (12.5, 28),
	(4.5, 20.5), (3.2, 17.6), (5.4, 16.4), (8.6, 18), (-0.6, 3.2))


def _glass(fl):
	"""Picture coordinates (0..512 across and down the glass) on the panel."""
	def at(x, y):
		u = W - INSET - (W - 2 * INSET) * x / 512.0
		h = H1 - INSET - (H1 - H0 - 2 * INSET - 1.2) * y / 512.0
		return fl.p(u, 0, h)
	return at


def _rect(at, x0, y0, x1, y1):
	return [at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)]


def build_icon(content: bool) -> bytes:
	return build_screen(GLASS, True, _personalization if content else None)


def _personalization(at, glass):
	"""F4's picture: a window with a yellow tab and colour swatches."""
	parts = []
	x0, y0, x1, y1 = 70, 150, 450, 430
	parts.append((_rect(at, x0 + 8, y0 + 10, x1 + 8, y1 + 10), floor.solid((0, 0, 0), 70)))
	parts.append((_rect(at, x0 - 3, y0 - 73, x0 + 233, y0 + 3), floor.solid(INK)))
	parts.append((_rect(at, x0 - 3, y0 - 3, x1 + 3, y1 + 3), floor.solid(INK)))
	parts.append((_rect(at, x0 + 3, y0 + 3, x1 - 3, y1 - 3), floor.solid(PAPER)))
	parts.append((_rect(at, x0 + 3, y0 - 67, x0 + 227, y0 - 3), floor.solid(YELLOW)))
	for i, colour in enumerate(SWATCHES):
		cx, cy = x0 + 40 + (i % 3) * 120, y0 + 40 + (i // 3) * 120
		parts.append((_rect(at, cx - 2, cy - 2, cx + 92, cy + 92), floor.solid(INK)))
		parts.append((_rect(at, cx + 2, cy + 2, cx + 88, cy + 88), floor.solid(colour)))
	return parts


def _touched(at, glass):
	"""The glass where the finger is: a ring, in picture coordinates."""
	def disc(radius):
		return [at(TOUCH_AT[0] + radius * math.cos(t), TOUCH_AT[1] + radius * math.sin(t))
			for t in (2 * math.pi * i / 40 for i in range(40))]
	return [(disc(120), floor.solid((255, 255, 255), 90)),
		(disc(90), floor.solid((255, 255, 255))),
		(disc(62), floor.solid((0, 110, 235)))]


def build_touch_screen() -> bytes:
	hand = [(TOUCH_TIP[0] + x * TOUCH_HAND_SIZE, TOUCH_TIP[1] + y * TOUCH_HAND_SIZE)
		for x, y in TOUCH_HAND]
	return build_screen(GLASS, True, _touched, [(hand, floor.BLACK, 4),
		(hand, floor.linear(hand, (255, 255, 255), (196, 204, 216)))])


def build_screen(glass, wave: bool, content=None, in_front=()) -> bytes:
	"""F1 with `glass` (top and bottom colour), the soft wave or not, and
	content(at, glass) giving parts on the glass in picture coordinates
	(0..512 across and down, _glass). `in_front` are parts drawn over
	everything, in the icon's own coordinates. scripts/generate-crt-icons.py
	draws the other programs' pictures with it."""
	fl = floor.Floor(FRONT)
	cast = [(u, v, h) for u in (0, W) for v in (0, D) for h in (H0, H1)]
	cast += [(u, v, FOOT[5]) for u in FOOT[:2] for v in FOOT[2:4]]
	cast += [(u, v, 0) for u in (FOOT[0] - 1.5, FOOT[1]) for v in (FOOT[2] - 1.5, FOOT[3] + 1.5)]
	parts = [(fl.cast(cast), floor.SHADOW)]
	# The stand's lines first, so foot and neck read as one piece; then the
	# panel with its own line, which runs along its lower edge over the
	# neck, so the stand stands behind the screen (owner, 20 Dec 2026).
	def faces(box, top, left, right):
		f_left, f_right, f_top = fl.box(*box)
		return [(f_left, floor.solid(left)), (f_right, floor.solid(right)),
			(f_top, floor.linear(f_top, top[0], top[1]))]

	parts += [(fl.box_outline(*FOOT), floor.BLACK), (fl.box_outline(*NECK), floor.BLACK)]
	parts += faces(FOOT, STAND_TOP, STAND_LEFT, STAND_RIGHT)
	parts += faces(NECK, STAND_TOP, STAND_LEFT, STAND_RIGHT)
	panel = (0, W, 0, D, H0, H1)
	parts.append((fl.box_outline(*panel), floor.BLACK))
	parts += faces(panel, PANEL_TOP, RIM, PANEL_EDGE)
	# the black bezel inside a thin lighter rim along the front's edge, so
	# the black line round the screen stands apart from it (owner, 20 Dec
	# 2026)
	parts.append((fl.face([(W - RIM_WIDTH, 0, H0 + RIM_WIDTH), (RIM_WIDTH, 0, H0 + RIM_WIDTH),
		(RIM_WIDTH, 0, H1 - RIM_WIDTH), (W - RIM_WIDTH, 0, H1 - RIM_WIDTH)]), floor.solid(BEZEL)))
	at = _glass(fl)
	face = _rect(at, 0, 0, 512, 512)
	parts.append((face, floor.linear(face, glass[0], glass[1])))
	if wave:
		curve = [at(256 + 409 * math.cos(t), 563 + 251 * math.sin(t))
			for t in (2 * math.pi * i / 48 for i in range(48))]
		parts.append((floor.clip(curve, face), floor.solid(WAVE)))
	if content:
		parts += content(at, face)
	parts += in_front
	return floor.icon(parts)


SNIPPET = (
	"// SPDX-SnippetBegin\n"
	"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
	"// SPDX-License-Identifier: MIT\n"
	"// The flat screen (owner, 20 Dec 2026), in place of Haiku's CRT monitor.\n"
	"// Written by scripts/generate-screen-icons.py; do not edit the bytes by\n"
	"// hand.\n"
)


HAIKU_HEADER = (
	"/*\n"
	" * SPDX-FileCopyrightText: Haiku, Inc.\n"
	" * SPDX-License-Identifier: MIT\n"
	" *\n"
	" * {where}, copied into R5; Haiku's file has no header of its\n"
	" * own. The program icon is R5's, in the MIT snippet below.\n"
	" */\n")


def haiku_copy(copy: pathlib.Path, haiku: str) -> str:
	"""The text of R5's copy of a Haiku rdef: the copy if it is there, else
	Haiku's file from origin/main with an SPDX header (Haiku's rdefs have
	none) and without the blank line at its end."""
	if copy.is_file():
		text = copy.read_text(encoding="utf-8")
	else:
		text = subprocess.run(["git", "-C", str(ROOT), "show", "origin/main:" + haiku],
			check=True, capture_output=True).stdout.decode("utf-8").replace("\r\n", "\n")
	if "SPDX-License-Identifier" not in text.split("resource", 1)[0]:
		text = HAIKU_HEADER.format(where=haiku) + text
	return text.rstrip("\n") + "\n"


def screen_rdef(data: bytes) -> str:
	text = haiku_copy(SCREEN_RDEF, HAIKU_SCREEN_RDEF)
	block = SNIPPET + "resource vector_icon {\n" + floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n"
	return floor.replace_icon(text, block, SCREEN_RDEF.name).rstrip("\n") + "\n"


def icon_inc(data: bytes, name: str, about: str) -> str:
	rows = []
	for i in range(0, len(data), 12):
		rows.append("\t" + " ".join(f"0x{b:02x}," for b in data[i:i + 12]))
	return ("// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors\n"
		"// SPDX-License-Identifier: MIT\n"
		+ about + f"static const uint8 {name}[] = {{\n" + "\n".join(rows) + "\n};\n")


PERSONALIZATION_ABOUT = (
	"// The icon of the Personalization category of Settings (owner, 20 Dec\n"
	"// 2026): the flat screen with a window with a yellow tab and colour\n"
	"// swatches, in place of Haiku's Appearance glasses. Written by\n"
	"// scripts/generate-screen-icons.py; do not edit the bytes by hand.\n")
TOUCH_SCREEN_ABOUT = (
	"// The icon of the Touch screen page of Settings (owner, 25 Dec 2026): the\n"
	"// flat screen with a hand that touches the glass. It gets no wrench.\n"
	"// Written by scripts/generate-screen-icons.py; do not edit the bytes by\n"
	"// hand.\n")


def main() -> int:
	check = "--check" in sys.argv[1:]
	wanted = {SCREEN_RDEF: screen_rdef(build_icon(False)),
		PERSONALIZATION: icon_inc(build_icon(True), "kPersonalizationIcon", PERSONALIZATION_ABOUT),
		TOUCH_SCREEN: icon_inc(build_touch_screen(), "kTouchscreenIcon", TOUCH_SCREEN_ABOUT)}
	status = 0
	for path, text in wanted.items():
		name = path.relative_to(ROOT).as_posix()
		if check:
			live = path.read_text(encoding="utf-8") if path.is_file() else ""
			if live != text:
				print(f"{name}: differs; run scripts/generate-screen-icons.py")
				status = 1
			else:
				print(f"{name}: current")
			continue
		path.write_text(text, encoding="utf-8", newline="\n")
		print(f"{name}: written")
	return status


if __name__ == "__main__":
	raise SystemExit(main())
