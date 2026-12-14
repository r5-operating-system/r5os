#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Decodes an ACPI IVRS table (AMD I/O virtualization, AMD-Vi), as saved from
# /sys/firmware/acpi/tables/IVRS. Layout from the ACPI and AMD IOMMU
# specifications (AMD document 48882): the 48-byte header, IVHD blocks
# (types 10h, 11h, 40h) with their device entries, and IVMD blocks (20h, 21h,
# 22h). Used for the IOMMU reference capture (docs/design/IOMMU-RESEARCH.md,
# section 7). Runs on the Linux live stick and on the pc; no dependencies.
#
# Usage: ivrs-decode.py IVRS.bin          full decode
#        ivrs-decode.py --bases IVRS.bin  one IOMMU MMIO base per line (hex)

import struct
import sys

IVHD_TYPES = {0x10: 24, 0x11: 40, 0x40: 40}
IVMD_TYPES = {0x20: 'all devices', 0x21: 'one device', 0x22: 'device range'}
SPECIAL = {1: 'IOAPIC', 2: 'HPET'}


def bdf(devid):
	return '%02x:%02x.%x' % (devid >> 8, (devid >> 3) & 0x1f, devid & 7)


def device_entries(data, pos, end, out):
	"""Walk the device entries of one IVHD block. Entry types 00h-3Fh are 4
	bytes, 40h-7Fh are 8 bytes, F0h (ACPI HID) has a variable length."""
	while pos < end:
		t = data[pos]
		if t < 0x40:
			size = 4
		elif t < 0x80:
			size = 8
		elif t == 0xf0:
			if pos + 22 > end:
				out.append('    %04x: F0h entry cut off' % pos)
				return
			size = 22 + data[pos + 21]
		else:
			out.append('    %04x: type %02xh, unknown length; stop' % (pos, t))
			return
		e = data[pos:pos + size]
		if len(e) < size:
			out.append('    %04x: entry cut off' % pos)
			return
		devid = struct.unpack_from('<H', e, 1)[0]
		dte = e[3]
		raw = e.hex()
		if t == 0x00:
			text = 'pad'
		elif t == 0x01:
			text = 'all devices, DTE 0x%02x' % dte
		elif t == 0x02:
			text = 'select %s, DTE 0x%02x' % (bdf(devid), dte)
		elif t == 0x03:
			text = 'range start %s, DTE 0x%02x' % (bdf(devid), dte)
		elif t == 0x04:
			text = 'range end %s' % bdf(devid)
		elif t == 0x42:
			alias = struct.unpack_from('<H', e, 5)[0]
			text = 'alias select %s -> %s, DTE 0x%02x' % (bdf(devid), bdf(alias), dte)
		elif t == 0x43:
			alias = struct.unpack_from('<H', e, 5)[0]
			text = 'alias range start %s -> %s, DTE 0x%02x' % (bdf(devid), bdf(alias),
				dte)
		elif t == 0x46:
			ext = struct.unpack_from('<I', e, 4)[0]
			text = 'extended select %s, DTE 0x%02x, ext 0x%08x' % (bdf(devid), dte, ext)
		elif t == 0x47:
			ext = struct.unpack_from('<I', e, 4)[0]
			text = 'extended range start %s, DTE 0x%02x, ext 0x%08x' % (bdf(devid),
				dte, ext)
		elif t == 0x48:
			handle = e[4]
			src = struct.unpack_from('<H', e, 5)[0]
			variety = SPECIAL.get(e[7], 'variety %d' % e[7])
			text = 'special %s handle %d, source %s, DTE 0x%02x' % (variety, handle,
				bdf(src), dte)
		elif t == 0xf0:
			hid = e[4:12].rstrip(b'\0').decode('ascii', 'replace')
			cid = e[12:20].rstrip(b'\0').decode('ascii', 'replace')
			uid = e[22:size].rstrip(b'\0').decode('ascii', 'replace')
			text = 'ACPI HID %s CID %s UID %s at %s, DTE 0x%02x' % (hid, cid or '-',
				uid or '-', bdf(devid), dte)
		else:
			text = 'type %02xh' % t
		out.append('    %04x: %-60s [%s]' % (pos, text, raw))
		pos += size


def decode(data):
	out = []
	bases = []
	if len(data) < 48 or data[0:4] != b'IVRS':
		return ['not an IVRS table (%d bytes)' % len(data)], bases
	length = struct.unpack_from('<I', data, 4)[0]
	rev = data[8]
	oem = data[10:16].decode('ascii', 'replace')
	table = data[16:24].decode('ascii', 'replace')
	ivinfo = struct.unpack_from('<I', data, 36)[0]
	out.append('IVRS length %d (file %d), revision %d, OEM %s %s' % (length,
		len(data), rev, oem, table))
	out.append('IVinfo 0x%08x: EFRSup %d, DMA guard opt-in %d, VA size %d, '
		'PA size %d, GVA size %d' % (ivinfo, ivinfo & 1, (ivinfo >> 1) & 1,
		(ivinfo >> 15) & 0x7f, (ivinfo >> 8) & 0x7f, (ivinfo >> 5) & 7))
	if sum(data[:length]) & 0xff:
		out.append('WARNING: checksum does not add up to 0')
	pos = 48
	end = min(length, len(data))
	while pos + 4 <= end:
		t, flags, size = struct.unpack_from('<BBH', data, pos)
		if size < 4 or pos + size > end:
			out.append('%04x: block type %02xh length %d runs past the table; stop'
				% (pos, t, size))
			break
		if t in IVHD_TYPES:
			devid, cap, base, seg, info = struct.unpack_from('<HHQHH', data, pos + 4)
			bases.append(base)
			out.append('')
			out.append('%04x: IVHD type %02xh, length %d, flags 0x%02x' % (pos, t, size,
				flags))
			out.append('  IOMMU device %s, capability offset 0x%02x, PCI segment %d'
				% (bdf(devid), cap, seg))
			out.append('  MMIO base 0x%016x' % base)
			out.append('  IOMMU info 0x%04x: MSI number %d, unit id 0x%02x' % (info,
				info & 0x1f, (info >> 8) & 0x1f))
			if t == 0x10:
				feat = struct.unpack_from('<I', data, pos + 20)[0]
				out.append('  feature reporting 0x%08x' % feat)
			else:
				attr, efr, efr2 = struct.unpack_from('<IQQ', data, pos + 20)
				out.append('  attributes 0x%08x' % attr)
				out.append('  EFR image 0x%016x' % efr)
				out.append('  EFR2 image 0x%016x' % efr2)
			out.append('  device entries:')
			device_entries(data, pos + IVHD_TYPES[t], pos + size, out)
		elif t in IVMD_TYPES:
			devid, aux, _res, start, mlen = struct.unpack_from('<HHQQQ', data, pos + 4)
			out.append('')
			out.append('%04x: IVMD type %02xh (%s), flags 0x%02x' % (pos, t,
				IVMD_TYPES[t], flags))
			out.append('  device %s, aux 0x%04x' % (bdf(devid), aux))
			out.append('  memory 0x%016x - 0x%016x (%d bytes)' % (start,
				start + mlen - 1 if mlen else start, mlen))
			out.append('  unity map %d, read %d, write %d, exclusion range %d' % (
				flags & 1, (flags >> 1) & 1, (flags >> 2) & 1, (flags >> 3) & 1))
		else:
			out.append('')
			out.append('%04x: unknown block type %02xh, length %d' % (pos, t, size))
		pos += size
	out.append('')
	out.append('%d IVHD block(s), MMIO bases: %s' % (len(bases),
		' '.join('0x%x' % b for b in bases) or 'none'))
	return out, bases


def main():
	args = sys.argv[1:]
	only_bases = '--bases' in args
	args = [a for a in args if a != '--bases']
	if len(args) != 1:
		sys.exit('usage: ivrs-decode.py [--bases] IVRS.bin')
	with open(args[0], 'rb') as f:
		data = f.read()
	lines, bases = decode(data)
	if only_bases:
		# Two IVHD types can describe the same unit; print each base once.
		seen = []
		for b in bases:
			if b not in seen:
				seen.append(b)
				print('0x%x' % b)
		return 0 if bases else 1
	print('\n'.join(lines))
	return 0 if bases else 1


if __name__ == '__main__':
	sys.exit(main())
