#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write Login's program icon: a sign-in card with Haiku's closed padlock.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 14, "C1"): an R5 sign-in card lying on Haiku's floor axes, with a
blue band, a portrait and two lines, the black line round it and its
shadow on the floor; in front of it Haiku's closed padlock, the
Action_Logout icon R5 already uses as R5_ICON_LOCKED, scaled and placed.
Its black line is wider before the scaling, so it is as wide as the card's
(owner, 22 Dec 2026). It replaces Haiku's Login icon (the dog with a card).

The card is R5's drawing (MIT, R5 Operating System Contributors), written
with scripts/floor_icon.py. The padlock's bytes are read from
distro/icons/lock_icons.inc (Haiku, Inc., MIT,
distro/icons/HAIKU_ICON_NOTICE.txt).

	python3 scripts/generate-login-icon.py          write the icon
	python3 scripts/generate-login-icon.py --check  fail when it differs

It writes the vector_icon of distro/login/Login.rdef.
"""
from __future__ import annotations

import importlib.util
import math
import pathlib
import re
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parent
RDEF = ROOT / "distro" / "login" / "Login.rdef"
LOCKS = ROOT / "distro" / "icons" / "lock_icons.inc"

_spec = importlib.util.spec_from_file_location("floor_icon", SCRIPTS / "floor_icon.py")
floor = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(floor)

FRONT = (30.0, 55.0)		# the card's front corner, as the sketch
CARD_W, CARD_L, CARD_T = 30.0, 42.0, 1.4
LOCK_SCALE = 0.55		# the padlock, of the whole icon
LOCK_LINES = {1: 7, 8: 7}	# body and shackle: 7 * 0.55 is about Haiku's 4
LOCK_AT = (30.0, 26.0)		# its top left corner

CARD = ((0xFF, 0xFF, 0xFF), (0xE6, 0xEC, 0xF4))
CARD_LEFT = (214, 220, 230)
CARD_RIGHT = (170, 178, 192)
BAND = ((0x9C, 0xC8, 0xFF), (0x00, 0x6A, 0xD6))	# over the whole icon's height
PORTRAIT = (0x94, 0xA3, 0xB8)
LINE = (0xB4, 0xBE, 0xCC)

SNIPPET = (
	"// SPDX-SnippetBegin\n"
	"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
	"// SPDX-SnippetCopyrightText: Haiku, Inc.\n"
	"// SPDX-License-Identifier: MIT\n"
	"// Login's program icon: an R5 sign-in card with Haiku's closed padlock\n"
	"// (Action_Logout, distro/icons/lock_icons.inc) in front (owner, 20 Dec\n"
	"// 2026). Written by scripts/generate-login-icon.py; do not edit the bytes\n"
	"// by hand.\n"
)


def closed_padlock() -> bytes:
	text = LOCKS.read_text(encoding="utf-8")
	block = text[text.index("kLockedIcon[]"):]
	block = block[block.index("{") + 1:block.index("};")]
	return bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", block))


def build_icon() -> bytes:
	fl = floor.Floor(FRONT)
	W, L, T = CARD_W, CARD_L, CARD_T
	parts = [(fl.cast([(u, v, T + 1) for u in (0, W) for v in (0, L)]
		+ [(u, v, 0) for u in (-1.5, W) for v in (-1.5, L + 1.5)]), floor.SHADOW)]
	parts.append((fl.box_outline(0, W, 0, L, 0, T), floor.BLACK))
	left, right, top = fl.box(0, W, 0, L, 0, T)
	parts.append((left, floor.solid(CARD_LEFT)))
	parts.append((right, floor.solid(CARD_RIGHT)))
	parts.append((top, floor.linear(top, CARD[0], CARD[1])))

	def on_card(points):
		return [fl.p(u, v, T) for u, v in points]

	def quad(u0, v0, u1, v1):
		return on_card([(u0, v0), (u1, v0), (u1, v1), (u0, v1)])

	parts.append((quad(0, L * 0.78, W, L), ("linear", 0.0, 64.0, BAND[0], BAND[1])))
	head = [(W * 0.62 + 5 * math.cos(t), L * 0.48 + 5 * math.sin(t))
		for t in (2 * math.pi * i / 32 for i in range(32))]
	parts.append((on_card(head), floor.solid(PORTRAIT)))
	shoulders = [(W * 0.62 + 7.5 * math.cos(t), L * 0.27 + 6.5 * math.sin(t))
		for t in (math.pi * i / 16 for i in range(17))]
	parts.append((on_card(shoulders), floor.solid(PORTRAIT)))
	for k, u in enumerate((W * 0.30, W * 0.18)):
		parts.append((quad(u - 1, L * 0.14, u + 1, L * (0.66 if k == 0 else 0.54)),
			floor.solid(LINE)))
	place = (LOCK_SCALE, 0.0, 0.0, LOCK_SCALE, LOCK_AT[0], LOCK_AT[1])
	return floor.icon(parts, [(floor.restroked(closed_padlock(), LOCK_LINES), place)])


def rdef_with(text: str, data: bytes) -> str:
	block = SNIPPET + "resource vector_icon {\n" + floor.quoted(data) + "\n};\n// SPDX-SnippetEnd\n"
	return floor.replace_icon(text, block, RDEF.name)


def main() -> int:
	check = "--check" in sys.argv[1:]
	data = build_icon()
	text = RDEF.read_text(encoding="utf-8")
	wanted = rdef_with(text, data)
	if check:
		if text != wanted:
			print(f"{RDEF.name}: the icon differs; run scripts/generate-login-icon.py")
			return 1
		print(f"{RDEF.name}: the icon is current ({len(data)} bytes)")
		return 0
	RDEF.write_text(wanted, encoding="utf-8", newline="\n")
	print(f"{RDEF.name}: {len(data)} bytes")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
