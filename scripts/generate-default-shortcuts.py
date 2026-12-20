#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the image's default keyboard shortcuts (docs/design/AIROS-G6-KEYS.md,
"Shortcuts").

The image puts data/settings/shortcuts_settings in the home of its account.
Haiku's file has the three volume keys; R5's adds the two brightness keys and
the microphone key. The list is the one in R5DefaultShortcuts.h, which the
input agent runs for a person without the file and the Keyboard shortcuts page
of Settings writes when it makes the file: this script checks that the
commands are the same.

The file is a flattened BMessage (Haiku's "HMF1" format, MessagePrivate.h)
holding one archived ShortcutsSpec per key, as the Shortcuts preferences save
it: the command, the key, the four modifier columns at "(None)", the tester
that matches no modifier, and the LaunchCommandActuator.

    py scripts/generate-default-shortcuts.py          write the file
    py scripts/generate-default-shortcuts.py --check  fail if it differs
"""
from __future__ import annotations

import pathlib
import re
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "distro" / "rest" / "data" / "settings" / "shortcuts_settings"
HEADER = (ROOT / "distro" / "rest" / "src" / "add-ons" / "input_server"
	/ "filters" / "shortcut_catcher" / "R5DefaultShortcuts.h")

# HID usage pages and usages (HID Usage Tables 1.5; Haiku's
# USB_hid.h, USB_hid_page_consumer.h, USB_hid_page_telephony.h).
PAGE_TELEPHONY = 0x0b
PAGE_CONSUMER = 0x0c
CONSUMER_DISPLAY_BRIGHTNESS_INCREMENT = 0x6f
CONSUMER_DISPLAY_BRIGHTNESS_DECREMENT = 0x70
CONSUMER_MUTE = 0xe2
CONSUMER_VOLUME_INCREMENT = 0xe9
CONSUMER_VOLUME_DECREMENT = 0xea
TELEPHONY_PHONE_MUTE = 0x2f

# In the order of R5DefaultShortcuts.h.
SHORTCUTS = (
	("/bin/setvolume -t", PAGE_CONSUMER, CONSUMER_MUTE),
	("/bin/setvolume -i", PAGE_CONSUMER, CONSUMER_VOLUME_INCREMENT),
	("/bin/setvolume -d", PAGE_CONSUMER, CONSUMER_VOLUME_DECREMENT),
	("/bin/screenmode -b +0.0625", PAGE_CONSUMER,
		CONSUMER_DISPLAY_BRIGHTNESS_INCREMENT),
	("/bin/screenmode -b -0.0625", PAGE_CONSUMER,
		CONSUMER_DISPLAY_BRIGHTNESS_DECREMENT),
	("/bin/setvolume -M", PAGE_TELEPHONY, TELEPHONY_PHONE_MUTE),
)

# The modifier columns of the Shortcuts preferences (ShortcutsSpec.cpp,
# InitializeMetaMaps()): shift, control, command, option. "(None)" is
# HasBitsFieldTester(0, both).
B_SHIFT_KEY = 0x1
B_COMMAND_KEY = 0x2
B_CONTROL_KEY = 0x4
B_OPTION_KEY = 0x40
MODIFIER_COLUMNS = (B_SHIFT_KEY, B_CONTROL_KEY, B_COMMAND_KEY, B_OPTION_KEY)

# MessagePrivate.h
HASH_TABLE_SIZE = 5
FIELD_FLAG_VALID = 0x1
FIELD_FLAG_FIXED_SIZE = 0x2
MESSAGE_FLAG_VALID = 0x1
TYPE_STRING = b"CSTR"
TYPE_INT32 = b"LONG"
TYPE_MESSAGE = b"MSGG"


def hash_name(name: str) -> int:
	"""BMessage::_HashName()."""
	result = 0
	for byte in name.encode():
		char = byte - 256 if byte >= 128 else byte
		result = ((result << 7) ^ (result >> 24)) & 0xffffffff
		result = (result ^ (char & 0xffffffff)) & 0xffffffff
	return (result ^ (result << 12)) & 0xffffffff


def flatten(fields: list[tuple[str, bytes, list[bytes]]]) -> bytes:
	"""A BMessage with what 0, as BMessage::Flatten() writes it."""
	hash_table = [-1] * HASH_TABLE_SIZE
	next_field = [-1] * len(fields)
	for index, (name, _, _) in enumerate(fields):
		slot = hash_name(name) % HASH_TABLE_SIZE
		if hash_table[slot] < 0:
			hash_table[slot] = index
		else:
			other = hash_table[slot]
			while next_field[other] >= 0:
				other = next_field[other]
			next_field[other] = index

	field_headers = b""
	data = b""
	for index, (name, type_code, items) in enumerate(fields):
		raw_name = name.encode() + b"\0"
		fixed = type_code == TYPE_INT32
		if fixed:
			raw = b"".join(items)
		else:
			raw = b"".join(struct.pack("<I", len(item)) + item for item in items)
		flags = FIELD_FLAG_VALID | (FIELD_FLAG_FIXED_SIZE if fixed else 0)
		# The type code is a uint32 in host (little endian) order.
		field_headers += struct.pack("<HH4sIIIi", flags, len(raw_name),
			type_code[::-1], len(items), len(raw), len(data), next_field[index])
		data += raw_name + raw

	header = struct.pack("<4sII6iIII", b"HMF1", 0, MESSAGE_FLAG_VALID,
		-1, -1, -1, -1, -1, -1, len(data), len(fields), HASH_TABLE_SIZE)
	header += struct.pack(f"<{HASH_TABLE_SIZE}i", *hash_table)
	return header + field_headers + data


def string(value: str) -> bytes:
	return value.encode() + b"\0"


def int32(value: int) -> bytes:
	return struct.pack("<i", value)


def spec(command: str, key: int) -> bytes:
	"""ShortcutsSpec::Archive() of a row with no modifier."""
	slaves = [flatten([
		("class", TYPE_STRING, [string("HasBitsFieldTester")]),
		("rqBits", TYPE_INT32, [int32(0)]),
		("fbBits", TYPE_INT32, [int32(modifier)]),
	]) for modifier in MODIFIER_COLUMNS]
	tester = flatten([
		("class", TYPE_STRING, [string("MinMatchFieldTester")]),
		("mSlave", TYPE_MESSAGE, slaves),
		("mMin", TYPE_INT32, [int32(len(MODIFIER_COLUMNS))]),
	])
	# CreateCommandActuator(): a plain command is a LaunchCommandActuator
	# with the words of the command line.
	actuator = flatten([
		("class", TYPE_STRING, [string("LaunchCommandActuator")]),
		("largv", TYPE_STRING, [string(word) for word in command.split()]),
	])
	return flatten([
		# BArchivable::Archive() and ShortcutsSpec::Archive() both add it.
		("class", TYPE_STRING, [string("ShortcutsSpec")] * 2),
		("command", TYPE_STRING, [string(command)]),
		("key", TYPE_INT32, [int32(key)]),
		("mcidx", TYPE_INT32, [int32(0)] * len(MODIFIER_COLUMNS)),
		("modtester", TYPE_MESSAGE, [tester]),
		("act", TYPE_MESSAGE, [actuator]),
	])


def build() -> bytes:
	return flatten([("spec", TYPE_MESSAGE,
		[spec(command, (page << 16) | usage)
			for command, page, usage in SHORTCUTS])])


def check_header() -> None:
	commands = re.findall(r'\{\s*"([^"]+)"', HEADER.read_text(encoding="utf-8"))
	expected = [command for command, _, _ in SHORTCUTS]
	if commands != expected:
		raise SystemExit(f"{HEADER.name} lists {commands}, this script "
			f"{expected}: change both")


def main() -> int:
	check_header()
	data = build()
	if "--check" in sys.argv[1:]:
		if not OUTPUT.is_file() or OUTPUT.read_bytes() != data:
			print(f"{OUTPUT.relative_to(ROOT)} is not up to date: run "
				"scripts/generate-default-shortcuts.py", file=sys.stderr)
			return 1
		print("default shortcuts up to date")
		return 0
	OUTPUT.parent.mkdir(parents=True, exist_ok=True)
	OUTPUT.write_bytes(data)
	print(f"wrote {OUTPUT.relative_to(ROOT)} ({len(data)} bytes, "
		f"{len(SHORTCUTS)} shortcuts)")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
