#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Reads the display state under Linux, block by block, only where a block is
# powered and clocked (docs/HARDWARE-BRINGUP.md, "State dump"; HDMI round
# 14). The first version read every instance of all 5607 offsets and
# hard-locked the machine: a read of a power-gated or unclocked block stalls
# the bus.
#
# The list (regs-state.txt, from state-regs.py) gives every register a
# class: global (always read), pipe N (only when DOMAIN 2N and 2N+1 are
# powered and the HUBP and DPP clocks of pipe N are on), otg N (only when
# OTG N runs), dig N (only for --links), dsc N (only when DOMAIN 16+N is
# powered), skip (never). Every skipped block is written with its reason.
#
# Before every read the offset is written to progress.txt and fsynced; after
# it the register line is written to the output and fsynced. After a hard
# lock the next run reads progress.txt, names the register that hung, and
# skips its block (and anything given with --skip-block / --skip-offset).
#
# Usage: state-dump.py <regs-state.txt> <out.txt> <progress.txt>
#        [--pci 0000:04:00.0] [--links 0,1] [--via sysfs|debugfs]
#        [--skip-block NAME] [--skip-offset 0xNNNNN]

import argparse
import glob
import mmap
import os
import re
import sys


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('regs')
	ap.add_argument('out')
	ap.add_argument('progress')
	ap.add_argument('--pci', default='0000:04:00.0')
	ap.add_argument('--links', default='0,1')
	ap.add_argument('--via', choices=('sysfs', 'debugfs'), default='sysfs')
	ap.add_argument('--skip-block', action='append', default=[])
	ap.add_argument('--skip-offset', action='append', default=[])
	ap.add_argument('--bar-file', help='a file in place of resource5 (a test '
		'on another machine)')
	a = ap.parse_args()

	regs = []
	for line in open(a.regs):
		p = line.split()
		if len(p) >= 4:
			regs.append((p[0], int(p[1], 16), p[2], int(p[3])))
	byname = {n: o for n, o, k, i in regs}
	links = {int(x) for x in a.links.split(',') if x != ''}
	skip_offsets = {int(x, 16) for x in a.skip_offset}
	skip_blocks = set(a.skip_block)

	log = open(a.out + '.log', 'a')

	def note(text):
		print(text)
		log.write(text + '\n')
		log.flush()
		os.fsync(log.fileno())

	# A hang in the last run: the progress file names the register.
	if os.path.exists(a.progress):
		last = open(a.progress).read().split()
		if len(last) >= 3 and last[0] == 'reading':
			name, off = last[1], int(last[2], 16)
			note('the last run hung reading %s 0x%05x: skipping it and its block'
				% (name, off))
			skip_offsets.add(off)
			skip_blocks.add(block_of(name))

	if a.via == 'debugfs':
		path = None
		for d in glob.glob('/sys/kernel/debug/dri/*'):
			if os.path.exists(d + '/amdgpu_regs'):
				path = d + '/amdgpu_regs'
		if path is None:
			note('no amdgpu_regs in debugfs; use --via sysfs')
			return 1
		fd = os.open(path, os.O_RDONLY)
		read = lambda off: int.from_bytes(os.pread(fd, 4, off), 'little')
		note('reading through %s (amdgpu\'s own register access)' % path)
	else:
		fd = os.open(a.bar_file or '/sys/bus/pci/devices/%s/resource5' % a.pci,
			os.O_RDONLY | os.O_SYNC)
		m = mmap.mmap(fd, 0x80000, mmap.MAP_SHARED, mmap.PROT_READ)
		read = lambda off: int.from_bytes(m[off:off + 4], 'little')
		note('reading BAR5 of %s through sysfs (read only)' % a.pci)

	prog = os.open(a.progress, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
	out = os.open(a.out, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)

	def careful(name, off):
		"""Read one register: progress first, the value after, both fsynced."""
		os.pwrite(prog, ('reading %s 0x%05x\n' % (name, off)).ljust(80).encode(), 0)
		os.fsync(prog)
		v = read(off)
		os.write(out, ('%s 0x%05x 0x%08x\n' % (name, off, v)).encode())
		os.fsync(out)
		return v

	def reg(name):
		off = byname.get(name)
		return careful(name, off) if off is not None else None

	# What is powered and clocked (global registers only, then a pipe's
	# own clock registers only when its domains are on).
	def domain_on(d):
		v = reg('DOMAIN%d_PG_STATUS' % d)
		return v is not None and v != 0xffffffff and (v >> 30) & 3 == 0

	pipes, dscs, otgs = set(), set(), set()
	for n in range(4):
		if domain_on(2 * n) and domain_on(2 * n + 1):
			hubp = reg('HUBP%d_HUBP_CLK_CNTL' % n)
			dpp = reg('DPP_TOP%d_DPP_CONTROL' % n)
			if hubp is not None and hubp & 1 and dpp is not None and dpp & 0x10:
				pipes.add(n)
			else:
				note('pipe %d: powered, but HUBP clock 0x%x / DPP control 0x%x'
					' not both on: not read' % (n, hubp or 0, dpp or 0))
		else:
			note('pipe %d: power domain off: not read' % n)
	for n in range(3):
		if domain_on(16 + n):
			dscs.add(n)
		else:
			note('dsc %d: power domain off: not read' % n)
	for n in range(4):
		v = reg('OTG%d_OTG_CONTROL' % n)
		if v is not None and v != 0xffffffff and v & 1:
			otgs.add(n)
		else:
			note('otg %d: not running: its OTG/OPP/FMT/DPG not read' % n)
	note('read: pipes %s, otgs %s, dsc %s, links %s' % (sorted(pipes),
		sorted(otgs), sorted(dscs), sorted(links)))

	skipped = {}
	count = 0
	for name, off, kind, inst in regs:
		why = None
		if off in skip_offsets or block_of(name) in skip_blocks:
			why = 'skipped by name (an earlier hang or --skip)'
		elif kind == 'skip':
			why = 'never read (writeback, audio, VGA or unknown block)'
		elif kind == 'pipe' and inst not in pipes:
			why = 'pipe %d off' % inst
		elif kind == 'otg' and inst not in otgs:
			why = 'otg %d not running' % inst
		elif kind == 'dig' and inst not in links:
			why = 'link %d not connected' % inst
		elif kind == 'dsc' and inst not in dscs:
			why = 'dsc %d off' % inst
		if why:
			key = (block_of(name), why)
			skipped[key] = skipped.get(key, 0) + 1
			continue
		careful(name, off)
		count += 1
	for (block, why), n in sorted(skipped.items()):
		note('skipped %-24s %4d  %s' % (block, n, why))
	os.pwrite(prog, 'done'.ljust(80).encode(), 0)
	os.fsync(prog)
	note('%d registers read' % count)
	return 0


def block_of(name):
	m = re.match(r'^([A-Za-z_]+?\d*)_', name)
	return m.group(1) if m else name


if __name__ == '__main__':
	sys.exit(main())
