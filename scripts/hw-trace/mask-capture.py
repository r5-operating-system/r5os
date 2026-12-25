#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Masks a capture directory in place before it leaves the machine.

	mask-capture.py <dir> <map.json>

Text files: every MAC or Bluetooth address becomes MAC-<n>, the same
address always the same n (the map file keeps them between runs, and stays
in RAM, never on the stick); Wi-Fi network names, Bluetooth device names
and aliases, USB and other serial numbers, Bluetooth key material and the
values of Bluetooth notifications (key presses) become <masked>.
All-zero and broadcast addresses stay.
Binary files: kept only when they are ACPI tables (*.dat), HID report
descriptors (*.rdesc) or compressed register traces of the graphics driver
(*.mmio.zst); any other binary file is deleted.
A file whose size and time did not change since the last run is skipped.
"""

import json
import os
import re
import sys

MAC = re.compile(r"(?<![0-9A-Fa-f:.-])([0-9A-Fa-f]{2}(?:([:-])[0-9A-Fa-f]{2})"
	r"(?:\2[0-9A-Fa-f]{2}){4})(?![0-9A-Fa-f]|[:-][0-9A-Fa-f])")
# Bytes that a bus trace prints, never a network address (the I2C HID
# commands of the X1 run of 14 Dec 2026 were masked as MACs).
BUS_DATA = re.compile(r"\b(?:i2c_(?:write|read|reply|result)|smbus_\w+|hda_\w+):")
VALUE_RULES = [
	# Wi-Fi network names.
	re.compile(r"(\b(?:ssid|SSID|ESSID)\b\s*[:=]?\s*)(\S.*)$"),
	# Serial numbers (USB descriptors, kernel messages).
	re.compile(r"(\biSerial\s+\d+\s+)(\S.*)$"),
	re.compile(r"(\bSerial ?Number\s*[:=]\s*)(\S.*)$", re.I),
	re.compile(r"(\bserial\s*[:=]\s*)(\S.*)$", re.I),
	re.compile(r"(\bproduct_serial\s*:\s*)(\S.*)$"),
	# PCIe Device Serial Number (often the EUI-64 of a network card).
	re.compile(r"(\bDevice Serial Number\s+)(\S.*)$"),
]
# Colour codes (bluetoothctl) would hide a line's start from the rules.
ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]|\x01|\x02")
BT_RULES = [
	re.compile(r"^(\s*(?:Name|Alias)(?: \((?:complete|short)\))?:\s*)(\S.*)$"),
	# bluetoothctl: "Device MAC-1 <name>", "[CHG] Device MAC-1 Alias: <name>".
	re.compile(r"^(\s*(?:\[\w+\]\s*)?Device MAC-\d+\s+(?:Alias|Name):\s*)(\S.*)$"),
	re.compile(r"^(\s*(?:\[\w+\]\s*)?Device MAC-\d+\s+)([^:\s][^:]*)$"),
	re.compile(r"(\b(?:Long term key|Identity resolving key|Signature key|"
		r"Link key|Random number|Random|Confirm value|Public key X|"
		r"Public key Y|DHKey check|EDiv|Rand|Key)\s*:\s*)(\S.*)$"),
]
BT_DATA = re.compile(r"^(\s*Data(?:\[\d+\])?:\s*)([0-9a-fA-F ]+)$")
BT_NOTIFY = re.compile(r"Handle Value (?:Notification|Indication)|"
	r"Handle Multiple Value Notification")
KEEP_BINARY = (".dat", ".rdesc", ".mmio.zst")


def is_text(path):
	with open(path, "rb") as f:
		head = f.read(65536)
	if b"\0" in head:
		return False
	try:
		head.decode("utf-8")
	except UnicodeDecodeError as e:
		# A multibyte character cut at the end of the block is still text.
		return e.start > len(head) - 4
	return True


class Masker:
	def __init__(self, mapping):
		self.macs = mapping.setdefault("macs", {})

	def mac(self, m):
		a = m.group(1).lower().replace("-", ":")
		if a in ("00:00:00:00:00:00", "ff:ff:ff:ff:ff:ff"):
			return m.group(1)
		if a not in self.macs:
			self.macs[a] = len(self.macs) + 1
		return "MAC-%d" % self.macs[a]

	def line(self, s, bt):
		s = ANSI.sub("", s)
		if not BUS_DATA.search(s):
			s = MAC.sub(self.mac, s)
		for r in VALUE_RULES + (BT_RULES if bt else []):
			s = r.sub(lambda m: m.group(1) + "<masked>", s)
		return s


def mask_file(path, masker, bt):
	tmp = path + ".mask"
	notify = 0	# lines left in a notification block
	with open(path, encoding="utf-8", errors="replace") as src, \
			open(tmp, "w", encoding="utf-8") as dst:
		for raw in src:
			nl = raw.endswith("\n")
			s = masker.line(raw.rstrip("\n"), bt)
			if bt:
				if BT_NOTIFY.search(s):
					notify = 4
				elif notify:
					m = BT_DATA.match(s)
					if m:
						n = len(m.group(2).replace(" ", "")) // 2
						s = m.group(1) + "<masked %d bytes>" % n
					notify -= 1
			dst.write(s + ("\n" if nl else ""))
	os.replace(tmp, path)


def main():
	if len(sys.argv) != 3:
		sys.exit(__doc__)
	root, mapfile = sys.argv[1], sys.argv[2]
	try:
		with open(mapfile) as f:
			mapping = json.load(f)
	except (OSError, ValueError):
		mapping = {}
	seen = mapping.setdefault("files", {})
	masker = Masker(mapping)
	removed = 0
	done = 0
	for d, _dirs, files in os.walk(root):
		for name in files:
			path = os.path.join(d, name)
			st = os.stat(path)
			# Nothing to mask, and a program may just have opened it to write.
			if st.st_size == 0:
				continue
			stamp = "%d:%d" % (st.st_size, st.st_mtime_ns)
			if seen.get(path) == stamp:
				continue
			if not is_text(path):
				if not name.endswith(KEEP_BINARY):
					os.remove(path)
					removed += 1
					print("mask: removed binary %s" % path)
				continue
			bt = "bt" in os.path.relpath(path, root).split(os.sep)[0] \
				or name.startswith("bt") or name in ("run.txt", "kmsg.txt")
			mask_file(path, masker, bt)
			st = os.stat(path)
			seen[path] = "%d:%d" % (st.st_size, st.st_mtime_ns)
			done += 1
	with open(mapfile, "w") as f:
		json.dump(mapping, f)
	print("mask: %d files masked, %d addresses, %d binaries removed"
		% (done, len(masker.macs), removed))


if __name__ == "__main__":
	main()
