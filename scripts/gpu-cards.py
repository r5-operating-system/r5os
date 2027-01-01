#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The graphics cards that the makers' own drivers know, by PCI number.

    gpu-cards.py write AMDGPU I915    writes r5_gpu_cards.h
    gpu-cards.py check AMDGPU I915    fails when that file is not what these give
    gpu-cards.py selftest             shows that a change is seen

AMDGPU and I915 are folders with the files of Linux that
docs/design/gpu-linux-core lists (scripts/apply-gpu-maker.py unpacks them, and
runs the check each time the system is built). The numbers come from the tables
that the drivers themselves use: "pciidlist" of amdgpu_drv.c and of i915_pci.c.
Whether R5 shows a picture on an Intel card comes from the tables of
intel_extreme and intel_gart, which both have to know it.
A card of AMD that only radeon_hd knows gets a family of its own.

Nothing here decides which card is on. That is r5_gpu_maker.h.
"""

import pathlib
import re
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
ADD_ONS = "distro/graphics/src/add-ons/kernel/"
HEADERS = "distro/graphics/headers/private/graphics/"
HEADER = "distro/graphics/headers/private/r5gpu/r5_gpu_cards.h"
SCREEN = HEADERS + "intel_extreme/intel_extreme_devices.h"
GART = ADD_ONS + "busses/agp_gart/intel_gart.cpp"
RADEON = HEADERS + "radeon_hd/radeon_hd_devices.h"
AMD = "drivers/gpu/drm/amd/amdgpu/"
I915 = "drivers/gpu/drm/i915/i915_pci.c"
NUMBERS = "include/drm/intel/pciids.h"

HEAD = """\
/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Written by scripts/gpu-cards.py; do not edit. The graphics cards that amdgpu and
 * i915 of Linux know, by PCI number, from the tables that they use themselves.
 * r5_gpu_maker.h says on which of them they are on.
 */
#ifndef R5_GPU_CARDS_H
#define R5_GPU_CARDS_H


#include <SupportDefs.h>


"""


def fail(text):
	raise SystemExit("gpu-cards: " + text)


def read(path):
	"""Without comments, and without what "#if 0" leaves out."""
	text = pathlib.Path(path).read_text(encoding="utf-8")
	text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)
	return re.sub(r"^#if 0$.*?^#endif", "", text, flags=re.S | re.M)


def part(text, begin, what):
	"""From "begin" to the end of that table."""
	if text.count(begin) != 1:
		fail("%s: no single %r" % (what, begin))
	return text.split(begin, 1)[1].split("\n};", 1)[0]


def amd_cards(tree):
	"""The cards by number, and the numbers that amdgpu leaves to radeon."""
	drv = read(tree / AMD / "amdgpu_drv.c")
	table = part(drv, "struct pci_device_id pciidlist[] = {", "amdgpu_drv.c")
	row = re.compile(r"\{\s*PCI_DEVICE\(0x1002,\s*(0x[0-9A-Fa-f]{4})\),"
		r"\s*\.driver_data\s*=\s*CHIP_(\w+)((?:\s*\|\s*\w+)*)\s*\},?")
	cards = {}
	for number, chip, flags in row.findall(table):
		if "EXP_HW" in flags:
			fail("%s is experimental in amdgpu; what R5 does with it is not decided"
				% number)
		cards.setdefault(int(number, 16), chip)
	# What is left has to be the three rows for cards that bring their own table.
	rest = row.sub("", table)
	classes = re.findall(r"\.class = PCI_CLASS_(\w+) << 8,\s*\.class_mask = 0xffffff,"
		r"\s*\.driver_data = CHIP_IP_DISCOVERY \}", rest)
	if classes != ["DISPLAY_VGA", "DISPLAY_OTHER", "ACCELERATOR_PROCESSING"] \
			or rest.count("PCI_DEVICE") != 3:
		fail("amdgpu_drv.c has rows of another kind")

	# The first Cyan Skillfish loads other files than the second.
	device = read(tree / AMD / "amdgpu_device.c")
	second = re.search(r"case CHIP_CYAN_SKILLFISH:\s*if \(([^{;]*?)\)\s*"
		r"adev->apu_flags \|= AMD_APU_IS_CYAN_SKILLFISH2;", device)
	if second is None:
		fail("amdgpu_device.c does not say which cards are Cyan Skillfish 2")
	for number in re.findall(r"device == (0x[0-9A-Fa-f]{4})", second.group(1)):
		if cards.get(int(number, 16)) != "CYAN_SKILLFISH":
			fail("%s is no Cyan Skillfish" % number)
		cards[int(number, 16)] = "CYAN_SKILLFISH2"

	old = part(drv, "amdgpu_unsupported_pciidlist[] = {", "amdgpu_drv.c")
	for number in re.findall(r"0x[0-9A-Fa-f]{4}", old):
		if cards.setdefault(int(number, 16), "BEFORE_GCN") != "BEFORE_GCN":
			fail("%s is in both tables of amdgpu" % number)
	return cards


def intel_numbers(text):
	"""The numbers behind each INTEL_..._IDS of pciids.h."""
	text = text.replace("\\\n", " ")
	bodies = dict(re.findall(r"^#define (INTEL_\w+_IDS)\([^)]*\)(.*)$", text, re.M))
	found = {}

	def numbers(name):
		if name not in bodies:
			fail("pciids.h has no %s" % name)
		if name not in found:
			found[name] = []
			for number, other in re.findall(
					r"MACRO__\((0x[0-9A-Fa-f]{4})|(INTEL_\w+_IDS)\(", bodies[name]):
				found[name] += [int(number, 16)] if number else numbers(other)
			# One Ivy Bridge of Quanta, whose number other cards in the table have too.
			if not found[name] and "INTEL_QUANTA_VGA_DEVICE" not in bodies[name]:
				fail("%s has no numbers" % name)
		return found[name]

	return numbers


def intel_cards(tree):
	table = part(read(tree / I915), "struct pci_device_id pciidlist[] = {", "i915_pci.c")
	numbers = intel_numbers(read(tree / NUMBERS))
	row = re.compile(r"(INTEL_\w+_IDS)\(INTEL_VGA_DEVICE, &(\w+)_info\),")
	if re.sub(r"\{\s*\}|\s", "", row.sub("", table)) not in ("", ","):
		fail("i915_pci.c has rows of another kind")
	cards = {}
	for name, info in row.findall(table):
		# "skl_gt2" and "snb_m_gt1" are models of one family
		family = re.sub(r"(_[dmgq])?(_gt\d|_rsvd)?$", "", info).upper()
		for number in numbers(name):
			cards.setdefault(number, family)
	return cards


def rows_of(path, begin, column):
	"""The numbers in that column of a table of an R5 driver."""
	table = part(read(path), begin, path.name)
	return {int(numbers[column], 16) for numbers in
		(re.findall(r"0x[0-9A-Fa-f]{4}\b", line) for line in table.splitlines())
		if len(numbers) > column}


def header(amd, intel):
	both = rows_of(ROOT / SCREEN, "} kSupportedDevices[] = {", 0) \
		& rows_of(ROOT / GART, "} kSupportedDevices[] = {", 1)
	# Without a row amdgpu would look for the table of parts that a new card brings. An
	# old card has none, so what only radeon_hd knows stays there.
	amd = dict(amd)
	for number in rows_of(ROOT / RADEON, "} kSupportedDevices[] = {", 0) - set(amd):
		amd[number] = "ONLY_RADEON_HD"

	families = ["AMD_" + name for name in sorted(set(amd.values()))] \
		+ ["INTEL_" + name for name in dict.fromkeys(intel.values())]
	text = HEAD + "enum r5_gpu_family {\n\tR5_GPU_FAMILY_UNKNOWN,\n"
	text += "\t// a card of AMD with a table of its own parts: RDNA 3 and newer\n"
	text += "\tR5_GPU_AMD_DISCOVERY,\n"
	text += "".join("\tR5_GPU_%s,\n" % name for name in families) + "};\n\n"
	text += "struct r5_gpu_card {\n\tuint16\t\tvendor;\n\tuint16\t\tdevice;\n" \
		"\tuint8\t\tfamily;\n\t// whether a driver of R5 can show its picture\n" \
		"\tbool\t\thas_screen;\n};\n\n"
	text += "static const r5_gpu_card kR5GpuCards[] = {\n"
	for vendor, maker, cards in ((0x1002, "AMD", amd), (0x8086, "INTEL", intel)):
		for number, family in sorted(cards.items()):
			text += "\t{ 0x%04x, 0x%04x, R5_GPU_%s_%s, %s },\n" % (vendor, number, maker,
				family, "true" if maker == "AMD" or number in both else "false")
	return text + "};\n\n\n#endif\t/* R5_GPU_CARDS_H */\n"


def check(text, path):
	there = path.read_text(encoding="utf-8") if path.is_file() else ""
	if there != text:
		fail("%s is not what Linux and R5's tables give; run "
			"\"gpu-cards.py write\" with the same folders" % path)


def selftest():
	numbers = intel_numbers("#define INTEL_A_IDS(MACRO__, ...) \\\n"
		"\tMACRO__(0x1234, ## __VA_ARGS__), \\\n\tINTEL_B_IDS(MACRO__, ## __VA_ARGS__)\n"
		"#define INTEL_B_IDS(MACRO__, ...) \\\n\tMACRO__(0x9b41, ## __VA_ARGS__)\n")
	assert numbers("INTEL_A_IDS") == [0x1234, 0x9b41]
	text = header({0x15e7: "RENOIR"}, {number: "CML" for number in numbers("INTEL_A_IDS")})
	assert "{ 0x8086, 0x9b41, R5_GPU_INTEL_CML, true }" in text
	assert "{ 0x1002, 0x9513, R5_GPU_AMD_ONLY_RADEON_HD, true }" in text
	assert "{ 0x8086, 0x1234, R5_GPU_INTEL_CML, false }" in text
	with tempfile.TemporaryDirectory() as folder:
		path = pathlib.Path(folder) / "cards.h"
		path.write_text(text, encoding="utf-8")
		check(text, path)
		path.write_text(text.replace("0x9b41", "0x9b42"), encoding="utf-8")
		try:
			check(text, path)
		except SystemExit:
			print("ok gpu cards selftest")
			return
	fail("a changed table was not seen")


def main():
	if sys.argv[1:] == ["selftest"]:
		selftest()
		return
	if len(sys.argv) != 4 or sys.argv[1] not in ("write", "check"):
		raise SystemExit(__doc__)
	amd = amd_cards(pathlib.Path(sys.argv[2]))
	intel = intel_cards(pathlib.Path(sys.argv[3]))
	text = header(amd, intel)
	if sys.argv[1] == "write":
		(ROOT / HEADER).write_bytes(text.encode())
	else:
		check(text, ROOT / HEADER)
	print("gpu cards: %d of amdgpu, %d of i915" % (len(amd), len(intel)))


if __name__ == "__main__":
	main()
