#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the picture a Mac shows for the R5 USB stick.

The stick's EFI partition holds it as .VolumeIcon.icns (build/jam/ImageRules,
BuildEfiSystemPartition). It is Haiku's USB stick, the icon the usb_disk
driver has for such a disk (kDeviceIcon in icons.h), drawn at the sizes of an
icns file. Haiku's own VolumeIcon.icns is the same stick with Haiku's leaf on
it. It gets no R5 logo either: a disk icon has none (owner, 23 Dec 2026).

Usage (Windows Python or WSL, Python 3 with Pillow and numpy):

	py scripts/generate-volume-icon.py          # write the file
	py scripts/generate-volume-icon.py --check  # fail when it differs
"""

from __future__ import annotations

import importlib.util
import io
import pathlib
import re
import struct
import sys

from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / "distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/icons.h"
OUT = ROOT / "distro/rest/data/artwork/VolumeIcon.icns"

# The types of Haiku's file, with the side in pixels. ic04 and ic05 are
# compressed ARGB, the others PNG.
TYPES = [("ic04", 16), ("ic05", 32), ("ic11", 32), ("ic12", 64), ("ic07", 128),
	("ic13", 256), ("ic08", 256), ("ic14", 512), ("ic09", 512), ("ic10", 1024)]
ARGB = ("ic04", "ic05")


def renderer():
	path = ROOT / "docs/design/icon-perspective/measure_icons.py"
	spec = importlib.util.spec_from_file_location("measure_icons", path)
	module = importlib.util.module_from_spec(spec)
	sys.modules["measure_icons"] = module
	spec.loader.exec_module(module)
	return module


def stick() -> bytes:
	found = re.search(r"kDeviceIcon\[\]\s*=\s*\{(.*?)\}",
		SOURCE.read_text(encoding="utf-8"), re.S)
	if found is None:
		raise SystemExit(f"{SOURCE}: no kDeviceIcon")
	return bytes(int(value, 16)
		for value in re.findall(r"0x([0-9a-fA-F]{2})", found.group(1)))


def pack(channel: bytes) -> bytes:
	"""Apple's run length code: 0-127 copies n + 1 bytes, 128-255 repeats
	the next byte n - 125 times."""
	out, i = bytearray(), 0
	while i < len(channel):
		run = 1
		while run < 130 and channel[i:i + 1] == channel[i + run:i + run + 1]:
			run += 1
		if run >= 3:
			out += bytes((run + 125, channel[i]))
			i += run
			continue
		start = i
		while i < len(channel) and i - start < 128 and not (
				len(channel) - i >= 3
				and channel[i] == channel[i + 1] == channel[i + 2]):
			i += 1
		out.append(i - start - 1)
		out += channel[start:i]
	return bytes(out)


def unpack(data: bytes) -> bytes:
	out, i = bytearray(), 0
	while i < len(data):
		n = data[i]
		if n < 128:
			out += data[i + 1:i + 2 + n]
			i += 2 + n
		else:
			out += data[i + 1:i + 2] * (n - 125)
			i += 2
	return bytes(out)


def encode(kind: str, image: Image.Image) -> bytes:
	if kind in ARGB:
		red, green, blue, alpha = image.split()
		return b"ARGB" + b"".join(pack(band.tobytes())
			for band in (alpha, red, green, blue))
	stream = io.BytesIO()
	image.save(stream, "PNG", optimize=True)
	return stream.getvalue()


def decode(kind: str, side: int, data: bytes) -> Image.Image:
	if kind in ARGB:
		raw, size = unpack(data[4:]), side * side
		bands = [Image.frombytes("L", (side, side), raw[i * size:(i + 1) * size])
			for i in range(4)]
		return Image.merge("RGBA", bands[1:] + bands[:1])
	return Image.open(io.BytesIO(data)).convert("RGBA")


def read(data: bytes) -> dict[str, bytes]:
	if data[:4] != b"icns" or struct.unpack(">I", data[4:8])[0] != len(data):
		raise SystemExit(f"{OUT}: not an icns file")
	parts, at = {}, 8
	while at < len(data):
		size = struct.unpack(">I", data[at + 4:at + 8])[0]
		parts[data[at:at + 4].decode()] = data[at + 8:at + size]
		at += size
	return parts


def main() -> int:
	hvif = renderer()
	icon = hvif.parse(stick())
	drawn = {side: hvif.render(icon, side).convert("RGBA")
		for side in {side for _, side in TYPES}}

	if "--check" in sys.argv[1:]:
		parts = read(OUT.read_bytes())
		# The pictures, not the bytes: another Pillow packs a PNG otherwise.
		for kind, side in TYPES:
			if kind not in parts or decode(kind, side, parts[kind]).tobytes() \
					!= drawn[side].tobytes():
				print(f"{OUT}: {kind} differs, run "
					"scripts/generate-volume-icon.py")
				return 1
		print("VolumeIcon.icns is the USB stick of icons.h")
		return 0

	body = b"".join(kind.encode() + struct.pack(">I", len(data) + 8) + data
		for kind, data in ((kind, encode(kind, drawn[side]))
			for kind, side in TYPES))
	OUT.write_bytes(b"icns" + struct.pack(">I", len(body) + 8) + body)
	print(f"wrote {OUT} ({len(body) + 8} bytes)")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
