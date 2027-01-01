#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write Aomi's program icon: WebPositive's surfer in Aomi's colours.

Chosen by the owner on 20 Dec 2026 (docs/design/ICON-PERSPECTIVE.md,
section 11, "L3"): Haiku's WebPositive icon with the globe all lagoon
water (no land), the board in Aomi's ring blue, a spray of lagoon water in
place of the fire, and the surfer all white with dark hair. WebPositive
stays installed next to Aomi, so Aomi does not carry its icon unchanged.
It replaces the icon of 26 Nov 2026 (the pebble shape with a ring).

The icon is a changed copy of Haiku's, read from
haiku/src/apps/webpositive/WebPositive.rdef (from git when the working
tree has no haiku/): Copyright Haiku, Inc., MIT. This script changes only
colour bytes of its styles and leaves out the land; every path and every
other byte stay as Haiku wrote them.

	python3 scripts/generate-aomi-icon.py          write the icon
	python3 scripts/generate-aomi-icon.py --check  fail when it differs

It writes distro/artwork/aomi-icon.hvif and the vector_icon of
distro/apps/aomi/Aomi.rdef.
"""
from __future__ import annotations

import argparse
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = "haiku/src/apps/webpositive/WebPositive.rdef"
AOMI_HVIF = ROOT / "distro" / "artwork" / "aomi-icon.hvif"
AOMI_RDEF = ROOT / "distro" / "apps" / "aomi" / "Aomi.rdef"

# Shapes of WebPositive's icon, by their index in it.
GLOBE = (0, 1, 2, 3)
LAND = 3					# left out: the globe is all water
BOARD = (4, 5, 6, 7)
FLAMES = tuple(range(17, 28)) + (30, 31, 32)
SHIRT = (9,)
BODY = (10, 11, 12, 13, 14)
# One-pixel shapes where the foot meets the board and at the hand; the
# owner asked for the outline there.
PIXELS = (38, 39, 40, 41, 42, 43)

# Colour changes, applied in this order to the styles of those shapes:
# WebPositive's colour -> Aomi's (docs/design/AOMI-UI.md for the lagoon
# and the ring blue).
LAGOON_SEA = {(51, 255, 255): (0x5E, 0xEA, 0xD4), (0, 102, 255): (0x14, 0xB8, 0xA6),
	(0, 52, 204): (0x0E, 0x4F, 0x5C), (9, 180, 182): (0x14, 0xB8, 0xA6),
	(3, 55, 132): (0x0E, 0x4F, 0x5C), (5, 29, 97): (0x08, 0x33, 0x3C),
	(0, 51, 204): (0x0E, 0x4F, 0x5C)}
BLUE_BOARD = {(255, 252, 0): (0x9C, 0xB8, 0xFF), (255, 186, 54): (0x4E, 0x7B, 0xFB)}
SPRAY = {(255, 54, 0): (0x14, 0xB8, 0xA6), (255, 255, 0): (0xE6, 0xFF, 0xFA),
	(255, 156, 0): (0x5E, 0xEA, 0xD4), (255, 0, 0): (0x0E, 0x8A, 0x8A),
	(255, 188, 52): (0x9E, 0xF5, 0xE6), (255, 255, 201): (0xFF, 0xFF, 0xFF)}
WHITE_SHIRT = {(255, 0, 0): (0xFF, 0xFF, 0xFF), (192, 0, 0): (0xC8, 0xD2, 0xE0)}
SKIN = ((255, 229, 206), (236, 185, 137), (239, 188, 140), (212, 170, 130), (255, 203, 156))
WHITE, SHADE = (255, 255, 255), (196, 206, 222)
OUTLINE_PIXELS = {(195, 164, 20): (0, 0, 0), (89, 70, 53): (0, 0, 0), (157, 129, 96): (0, 0, 0)}


def white_skin() -> dict:
	"""The skin's tones to white and a cool grey, by their lightness."""
	table = {}
	for colour in SKIN:
		t = min(1.0, max(0.0, (sum(colour) / 3 - 170) / (250 - 170)))
		table[colour] = tuple(int(SHADE[i] + (WHITE[i] - SHADE[i]) * t) for i in range(3))
	return table


CHANGES = [(GLOBE, LAGOON_SEA), (BOARD, BLUE_BOARD), (FLAMES, SPRAY),
	(SHIRT, WHITE_SHIRT), (BODY, white_skin()), (PIXELS, OUTLINE_PIXELS)]


def read_source() -> str:
	path = ROOT / SOURCE
	if path.exists():
		return path.read_text(encoding="utf-8")
	return subprocess.run(["git", "-C", str(ROOT), "show", f"HEAD:{SOURCE}"],
		capture_output=True, check=True, text=True).stdout


def webpositive_icon() -> bytes:
	text = read_source()
	block = re.search(r"resource vector_icon \{(.*?)\};", text, re.S)
	if not block:
		raise SystemExit(f"{SOURCE}: no vector_icon")
	return bytes.fromhex("".join(re.findall(r'\$"([0-9A-Fa-f]*)"', block.group(1))))


class Walker:
	"""Where the colours of each style and the bytes of each shape are."""

	def __init__(self, data: bytes):
		self.data = data
		self.at = 4
		if data[:4] != b"ncif":
			raise SystemExit("not HVIF")
		self.colours = []		# per style: offsets of its rgb bytes
		self.shapes = []		# (start, end, style)
		self._styles()
		self._paths()
		self.shapes_at = self.at
		self._shapes()
		if self.at != len(data):
			raise SystemExit("HVIF has bytes after its shapes")

	def u8(self) -> int:
		value = self.data[self.at]
		self.at += 1
		return value

	def coord(self) -> None:
		if self.u8() & 128:
			self.at += 1

	def _styles(self) -> None:
		for _ in range(self.u8()):
			kind = self.u8()
			if kind in (1, 3):
				self.colours.append([self.at])
				self.at += 4 if kind == 1 else 3
			elif kind in (4, 5):
				self.colours.append([])
				self.at += 2 if kind == 4 else 1
			elif kind == 2:
				self.at += 1				# gradient type
				flags = self.u8()
				count = self.u8()
				if flags & 2:
					self.at += 6 * 3
				offsets = []
				for _ in range(count):
					self.at += 1			# stop offset
					if flags & 16:			# grey
						self.at += 1 if flags & 4 else 2
					else:
						offsets.append(self.at)
						self.at += 3 if flags & 4 else 4
				self.colours.append(offsets)
			else:
				raise SystemExit(f"style type {kind}")

	def _paths(self) -> None:
		for _ in range(self.u8()):
			flags = self.u8()
			count = self.u8()
			if flags & 8:
				for _ in range(count * 2):
					self.coord()
			elif flags & 4:
				commands = self.data[self.at:self.at + (count + 3) // 4]
				self.at += (count + 3) // 4
				for index in range(count):
					command = (commands[index // 4] >> ((index % 4) * 2)) & 3
					for _ in range((1, 1, 2, 6)[command]):
						self.coord()
			else:
				for _ in range(count * 6):
					self.coord()

	def _shapes(self) -> None:
		for _ in range(self.u8()):
			start = self.at
			if self.u8() != 10:
				raise SystemExit("shape type")
			style = self.u8()
			count = self.u8()			# path indices
			self.at += count
			flags = self.u8()
			if flags & 2:
				self.at += 6 * 3
			if flags & 32:
				self.coord()
				self.coord()
			if flags & 8:
				self.at += 2
			if flags & 16:
				for _ in range(self.u8()):
					kind = self.u8()
					self.at += {20: 6 * 3, 22: 9 * 3, 21: 3, 23: 3}[kind]
			self.shapes.append((start, self.at, style))


def icon() -> bytes:
	data = bytearray(webpositive_icon())
	walk = Walker(bytes(data))
	for shapes, table in CHANGES:
		for index in shapes:
			for at in walk.colours[walk.shapes[index][2]]:
				colour = tuple(data[at:at + 3])
				if colour in table:
					data[at:at + 3] = bytes(table[colour])
	start, end, _ = walk.shapes[LAND]
	count = walk.shapes_at
	data[count] -= 1
	del data[start:end]
	return bytes(data)


def quoted(data: bytes) -> str:
	text = data.hex().upper()
	return "\n".join('\t$"' + text[i:i + 64] + '"' for i in range(0, len(text), 64))


def rdef_with(text: str, data: bytes) -> str:
	block = (
		"// SPDX-SnippetBegin\n"
		"// SPDX-SnippetCopyrightText: Haiku, Inc. and its contributors\n"
		"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
		"// SPDX-License-Identifier: MIT\n"
		"// Aomi's program icon: Haiku's WebPositive icon in Aomi's colours\n"
		"// (owner, 20 Dec 2026). Written by scripts/generate-aomi-icon.py;\n"
		"// do not edit the bytes by hand.\n"
		"resource vector_icon {\n" + quoted(data) + "\n};\n"
		"// SPDX-SnippetEnd\n"
	)
	new, count = re.subn(
		r"(?:^// SPDX-SnippetBegin\n)?(?:^//[^\n]*\n)*^resource vector_icon \{.*?^\};\n"
		r"(?:^// SPDX-SnippetEnd\n)?", lambda _: block, text, count=1, flags=re.S | re.M)
	if count != 1:
		raise SystemExit(f"{AOMI_RDEF.relative_to(ROOT)}: no vector_icon found")
	return new


def main() -> None:
	parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
	parser.add_argument("--check", action="store_true",
		help="fail when Aomi.rdef or aomi-icon.hvif do not hold this icon")
	args = parser.parse_args()
	data = icon()
	raw = AOMI_RDEF.read_bytes().decode("utf-8")
	# Aomi.rdef has CRLF line ends in git; keep what the file has.
	newline = "\r\n" if "\r\n" in raw else "\n"
	text = raw.replace("\r\n", "\n")
	wanted = rdef_with(text, data)
	if args.check:
		if text != wanted or not AOMI_HVIF.exists() or AOMI_HVIF.read_bytes() != data:
			sys.exit("the Aomi icon differs from scripts/generate-aomi-icon.py; run it")
		print(f"Aomi icon OK ({len(data)} bytes)")
		return
	AOMI_RDEF.write_bytes(wanted.replace("\n", newline).encode("utf-8"))
	AOMI_HVIF.write_bytes(data)
	print(f"wrote the Aomi icon, {len(data)} bytes")


if __name__ == "__main__":
	main()
