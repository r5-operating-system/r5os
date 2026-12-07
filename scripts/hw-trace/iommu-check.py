#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Reads the IOMMU reference capture back on the pc and says what is missing
# (docs/design/IOMMU-RESEARCH.md, section 7). Give it the "iommu" folder from
# the R5TRACE stick, or its copy in generated/:
#   py scripts/hw-trace/iommu-check.py E:\iommu
# Exit code 0 when every boot is complete, 1 otherwise.
# Before the boots, --prepare puts the capture files on the stick:
#   py scripts/hw-trace/iommu-check.py --prepare E:\

import hashlib
import os
import re
import sys

# Files every boot must have, and those that only a boot with the IOMMU on has.
ALWAYS = ['run.txt', 'status.txt', 'cmdline.txt', 'kconfig.txt', 'ivrs.bin',
	'ivrs-decoded.txt', 'dmesg.txt', 'iommu-pci-config.bin', 'lspci.txt',
	'mmio-0.txt', 'iomem.txt', 'dcn-riommu.txt']
IOMMU_ON = ['sysfs-amd-iommu.txt', 'groups.tsv', 'dmesg-iommu.txt']
MODES = {
	'translated': ('Default domain type: Translated', ('DMA', 'DMA-FQ')),
	'pt': ('Default domain type: Passthrough', ('identity',)),
	'off': (None, ()),
}


def read(path, binary=False):
	try:
		with open(path, 'rb' if binary else 'r', errors=None if binary
				else 'replace') as f:
			return f.read()
	except OSError:
		return None


def check_boot(folder, mode, problems, notes):
	def missing(what):
		problems.append('%s: %s' % (mode, what))

	for name in ALWAYS + (IOMMU_ON if mode != 'off' else []):
		data = read(os.path.join(folder, name), binary=True)
		if not data:
			missing('%s missing or empty' % name)
	status = read(os.path.join(folder, 'status.txt')) or ''
	for line in status.splitlines():
		if line.startswith('FAIL'):
			missing('capture said: ' + line.strip())
		elif line.startswith('SKIP'):
			notes.append('%s: %s' % (mode, line.strip()))
	cmd = (read(os.path.join(folder, 'cmdline.txt')) or '').split()
	if 'iomem=relaxed' not in cmd:
		missing('booted without iomem=relaxed')
	want_line, want_types = MODES[mode]
	dmesg = read(os.path.join(folder, 'dmesg.txt')) or ''
	if want_line and want_line not in dmesg:
		missing("dmesg has no '%s'" % want_line)
	if mode == 'off' and 'AMD-Vi' in dmesg:
		missing('dmesg has AMD-Vi lines; was amd_iommu=off typed?')
	if want_types:
		groups = read(os.path.join(folder, 'groups.tsv')) or ''
		types = set(l.split('\t')[1] for l in groups.splitlines()[1:] if '\t' in l)
		if types and not types & set(want_types):
			missing('no group of type %s (found %s)' % ('/'.join(want_types),
				', '.join(sorted(types))))
		notes.append('%s: group types %s' % (mode, ', '.join(sorted(types)) or '-'))
	mmio = read(os.path.join(folder, 'mmio-0.txt')) or ''
	m = re.search(r'IommuEn (\d)', mmio)
	if m:
		notes.append('%s: IOMMU control IommuEn %s' % (mode, m.group(1)))
		if mode != 'off' and m.group(1) != '1':
			missing('IommuEn is 0 while Linux has the IOMMU on')
	dcn = read(os.path.join(folder, 'dcn-riommu.txt')) or ''
	vals = re.findall(r'= (0x[0-9a-f]+)', dcn)
	if vals:
		notes.append('%s: DCN rIOMMU CTRL0 %s STAT0 %s' % (mode, vals[0],
			vals[1] if len(vals) > 1 else '?'))


def prepare(target):
	"""Copies the capture files to the data stick with LF line endings (a
	Windows worktree checks them out with CRLF, and bash fails on CRLF)."""
	here = os.path.dirname(os.path.abspath(__file__))
	repo = os.path.dirname(os.path.dirname(here))
	main_generated = os.path.join(os.path.dirname(os.path.dirname(
		os.path.dirname(repo))), 'generated')
	state = 'hdmi-logs/round-7-linux'
	files = [(os.path.join(here, 'iommu-capture.sh'), 'iommu.sh'),
		(os.path.join(here, 'ivrs-decode.py'), 'ivrs-decode.py')]
	for gen in (os.path.join(repo, 'generated'), main_generated):
		if os.path.isfile(os.path.join(gen, state, 'state-dump.py')):
			files += [(os.path.join(gen, state, 'state-dump.py'), 'state-dump.py'),
				(os.path.join(gen, state, 'regs-state.txt'), 'regs-state.txt')]
			break
	else:
		print('note  state-dump.py not found under generated/%s: the whole '
			'display state (dcn-state) will be skipped' % state)
	for src, name in files:
		with open(src, 'rb') as f:
			data = f.read().replace(b'\r\n', b'\n')
		with open(os.path.join(target, name), 'wb') as f:
			f.write(data)
		print('copied %s -> %s' % (src, os.path.join(target, name)))
	return 0


def main():
	if len(sys.argv) == 3 and sys.argv[1] == '--prepare':
		return prepare(sys.argv[2])
	if len(sys.argv) != 2:
		sys.exit('usage: iommu-check.py <folder "iommu" from the R5TRACE stick>\n'
			'       iommu-check.py --prepare <R5TRACE stick, e.g. E:\\>')
	root = sys.argv[1]
	if not os.path.isdir(root):
		sys.exit('no folder %s' % root)
	problems = []
	notes = []
	hashes = {}
	for mode in MODES:
		folder = os.path.join(root, mode)
		# A second run of the same mode is <mode>-HHMMSS; take the latest.
		runs = sorted(d for d in os.listdir(root) if d == mode
			or re.fullmatch(re.escape(mode) + r'-\d{6}', d))
		if not runs:
			problems.append('%s: no boot (folder %s missing)' % (mode, folder))
			continue
		folder = os.path.join(root, runs[-1])
		notes.append('%s: read %s' % (mode, runs[-1]))
		check_boot(folder, mode, problems, notes)
		ivrs = read(os.path.join(folder, 'ivrs.bin'), binary=True)
		if ivrs:
			hashes[mode] = hashlib.sha256(ivrs).hexdigest()[:16]
	if len(set(hashes.values())) > 1:
		problems.append('IVRS differs between boots: %s' % hashes)
	for n in notes:
		print('note  ' + n)
	for p in problems:
		print('MISS  ' + p)
	print('complete' if not problems else '%d item(s) missing' % len(problems))
	return 0 if not problems else 1


if __name__ == '__main__':
	sys.exit(main())
