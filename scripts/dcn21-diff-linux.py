#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Compares R5's register access log (radeon_hd_dcn_access, written with
# "dcn_access_log true", docs/DISPLAY-DCN.md round 13) with amdgpu's
# mmiotrace of the same machine (generated/linux-live/out/trace.txt), so
# "matches Linux" is checked by machine, not by reading.
#
# Both files are mmiotrace lines "R|W <width> <time> <map> <phys> <value>
# ...". Linux's register BAR is map 31 at 0xd0500000; R5 writes its log with
# the same map number and base. Offsets are named from amdgpu's
# dcn_2_1_0_offset.h (BASE_IDX segments 0x12, 0xc0, 0x34c0, 0x9000,
# 0x2403c00), plus the VBIOS SMU mailbox (MP1 C2PMSG_67/83/91).
#
# It writes:
#   - the VBIOS SMU messages of both, side by side (message, parameter,
#     answer, the value the SMU set);
#   - registers Linux writes and R5 never writes (missing);
#   - registers R5 writes and Linux never writes (extra);
#   - registers both write whose last value differs;
#   - the order: registers whose first write comes in another order;
#   - registers Linux reads and R5 never reads (information).
# Each difference that matches a rule in EXPECTED is listed with its written
# reason; the rest are open. The counts are at the end.
#
# Usage:
#   scripts/dcn21-diff-linux.py --offsets <dcn_2_1_0_offset.h>
#       --linux <trace.txt> [--linux-end 72.7163] --r5 <radeon_hd_dcn_access>
#       [--out report.txt]

import argparse
import difflib
import re
import sys

BASES = [0x12, 0xC0, 0x34C0, 0x9000, 0x2403C00]
BAR = 0xd0500000
SMU_MSG = 0x58a0c	# MP1_SMN_C2PMSG_67
SMU_PARAM = 0x58a4c	# MP1_SMN_C2PMSG_83
SMU_RESP = 0x58a6c	# MP1_SMN_C2PMSG_91
SMU_NAMES = {
	0x1: 'TestMessage', 0x2: 'GetSmuVersion', 0x3: 'PowerUpGfx',
	0x4: 'SetDispclkFreq', 0x5: 'SetDprefclkFreq', 0x6: 'PowerDownGfx',
	0x7: 'SetDppclkFreq', 0x8: 'SetHardMinDcfclkByFreq',
	0x9: 'SetMinDeepSleepDcfclk', 0xa: 'SetPhyclkVoltageByFreq',
	0xb: 'GetFclkFrequency', 0xc: 'SetDisplayCount',
	0xd: 'EnableTmdp48MHzRefclkPwrDown', 0xe: 'UpdatePmeRestore',
	0xf: 'IsPeriodicRetrainingDisabled',
}

# SMU messages R5 sends with another parameter on purpose.
SMU_EXPECTED = {
	0x4: "DISPCLK 720 MHz: R5's panel runs on one pipe (Linux splits it)",
	0x7: "DPPCLK 720 MHz: R5's panel runs on one pipe (Linux splits it)",
}

# Differences with a known reason. (regex on the register name, the kinds it
# covers, the reason). Kinds: missing, extra, value, order, read.
EXPECTED = [
	(r'^(HUBP|HUBPREQ|HUBPRET|DPP_TOP|CNVC_CFG|CNVC_CUR|CM|DSCL|MPCC|'
		r'MPCC_OGAM)[03]_', 'missing extra value order read',
		"pipes 0 and 3 are the panel's; Linux splits the eDP panel over them, "
		"R5 leaves the firmware's panel alone"),
	(r'^(OTG|ODM|OPP_PIPE|OPPBUF|FMT|DPG|OPTC)0_', 'missing extra value order read',
		"OTG/OPP 0 is the panel's"),
	(r'^DPG1_', 'missing extra value order',
		"R5 keeps the DPG squares during the replay (round 11) and switches the "
		"DPG off itself afterwards"),
	(r'^HUBPREQ[12]_DCSURF_(PRIMARY|SECONDARY)_SURFACE_ADDRESS(_HIGH)?$',
		'value', "the surface address is R5's buffer, not amdgpu's"),
	(r'^DCN_VM_CONTEXT0_', 'value',
		"VMID 0 mirrors R5's own GART (round 10), not amdgpu's"),
	(r'^(BIOS_SCRATCH|VGA_|D[0-9]VGA_|DCFE|DCCG_AUDIO|AZALIA|AZF)', 'missing extra value order read',
		"VGA, BIOS scratch and audio: not part of the HDMI picture"),
	(r'_INTERRUPT|_INT_|IHC_|DMCUB_.*INT', 'missing extra value order read',
		"R5 has no display interrupt handler"),
	(r'^DCHVM_(RIOMMU_CTRL0|CLK_CTRL)$', 'missing',
		"dcn21_dchvm_init() writes these only after RIOMMU_ACTIVE; there is no "
		"IOMMU under R5, so Linux's own code would skip them too"),
	(r'^DPPCLK[03]_DTO_PARAM$', 'missing extra value order',
		"the DPP DTOs of the panel's pipes 0 and 3"),
]


def load_names(path):
	text = open(path, encoding='utf-8', errors='replace').read()
	off, idx = {}, {}
	for m in re.finditer(r'#define\s+mm(\w+?)(_BASE_IDX)?\s+(0x[0-9a-fA-F]+|\d+)\b',
			text):
		name, base, value = m.group(1), m.group(2), int(m.group(3), 0)
		if base:
			idx[name] = value
		else:
			off[name] = value
	names = {}
	for name, value in off.items():
		if name in idx and idx[name] < len(BASES):
			names.setdefault((BASES[idx[name]] + value) * 4, name)
	names[SMU_MSG] = 'MP1_SMN_C2PMSG_67'
	names[SMU_PARAM] = 'MP1_SMN_C2PMSG_83'
	names[SMU_RESP] = 'MP1_SMN_C2PMSG_91'
	return names


def load(path, end=None):
	"""(time, 'R'|'W', byte offset, value) of map 31, in order."""
	rows = []
	for line in open(path, encoding='utf-8', errors='replace'):
		p = line.split()
		if len(p) < 6 or p[0] not in ('R', 'W') or p[3] != '31':
			continue
		t = float(p[2])
		if end is not None and t > end:
			break
		rows.append((t, p[0], int(p[4], 16) - BAR, int(p[5], 16)))
	return rows


def smu_messages(rows):
	out = []
	param = None
	pending = None
	for t, rw, off, v in rows:
		if rw == 'W' and off == SMU_PARAM:
			param = v
		elif rw == 'W' and off == SMU_MSG:
			pending = [v, param, None, None]
			out.append(pending)
		elif rw == 'R' and pending is not None:
			if off == SMU_RESP and v != 0 and pending[2] is None:
				pending[2] = v
			elif off == SMU_PARAM and pending[2] is not None and pending[3] is None:
				pending[3] = v
	return out


def reason(name, kind):
	for pattern, kinds, why in EXPECTED:
		if kind in kinds.split() and re.search(pattern, name):
			return why
	return None


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('--offsets', required=True)
	ap.add_argument('--linux', required=True)
	ap.add_argument('--linux-end', type=float, default=72.7163,
		help='the time Linux has the plane on (default: the end of the '
		'replayed commit, 72.7163 s)')
	ap.add_argument('--r5', required=True)
	ap.add_argument('--only', help='compare only registers whose name matches '
		'this regex (the SMU mailbox is always kept), e.g. the plane blocks for '
		'a dry run that models only the plane')
	ap.add_argument('--out')
	a = ap.parse_args()

	names = load_names(a.offsets)
	name = lambda off: names.get(off, 'byte_0x%05x' % off)
	linux = load(a.linux, a.linux_end)
	r5 = load(a.r5)
	if a.only:
		keep = re.compile(a.only)
		smu = (SMU_MSG, SMU_PARAM, SMU_RESP)
		linux = [r for r in linux if r[2] in smu or keep.search(name(r[2]))]
		r5 = [r for r in r5 if r[2] in smu or keep.search(name(r[2]))]
	out = open(a.out, 'w', encoding='utf-8') if a.out else sys.stdout
	w = lambda s='': print(s, file=out)

	w('# Linux %d accesses (to %.4f s), R5 %d accesses' % (len(linux),
		a.linux_end, len(r5)))

	w('\n## VBIOS SMU messages (message, parameter, answer, value set)')
	ls, rs = smu_messages(linux), smu_messages(r5)
	fmt = lambda m: '%s(%s) -> %s, %s' % (SMU_NAMES.get(m[0], hex(m[0])),
		m[1], m[2], m[3]) if m else '-'
	sm = difflib.SequenceMatcher(a=[(m[0], m[1]) for m in ls],
		b=[(m[0], m[1]) for m in rs], autojunk=False)
	smu_diffs = 0
	for op, i1, i2, j1, j2 in sm.get_opcodes():
		for k in range(max(i2 - i1, j2 - j1)):
			lm = ls[i1 + k] if i1 + k < i2 else None
			rm = rs[j1 + k] if j1 + k < j2 else None
			note = ''
			if op == 'equal':
				mark = '  '
			elif lm and rm and lm[0] == rm[0] and lm[0] in SMU_EXPECTED:
				mark = '  '
				note = '  [expected: %s]' % SMU_EXPECTED[lm[0]]
			else:
				mark = '!!'
				smu_diffs += 1
			w('%s linux %-44s r5 %s%s' % (mark, fmt(lm), fmt(rm), note))

	def writes(rows):
		order, last = [], {}
		for t, rw, off, v in rows:
			if rw != 'W' or off in (SMU_MSG, SMU_PARAM, SMU_RESP):
				continue
			n = name(off)
			if n not in last:
				order.append(n)
			last[n] = v
		return order, last

	def reads(rows):
		return {name(off) for t, rw, off, v in rows if rw == 'R'}

	lorder, llast = writes(linux)
	rorder, rlast = writes(r5)
	counts = {}
	explained = {}

	def item(kind, n, text):
		why = reason(n, kind)
		if why:
			explained[kind] = explained.get(kind, 0) + 1
			w('   %-8s %-56s %s  [expected: %s]' % (kind, n, text, why))
		else:
			counts[kind] = counts.get(kind, 0) + 1
			w('!! %-8s %-56s %s' % (kind, n, text))

	w('\n## Registers Linux writes, R5 never (missing)')
	for n in lorder:
		if n not in rlast:
			item('missing', n, 'linux last 0x%08x' % llast[n])
	w('\n## Registers R5 writes, Linux never (extra)')
	for n in rorder:
		if n not in llast:
			item('extra', n, 'r5 last 0x%08x' % rlast[n])
	w('\n## Last value differs')
	for n in lorder:
		if n in rlast and rlast[n] != llast[n]:
			item('value', n, 'linux 0x%08x r5 0x%08x' % (llast[n], rlast[n]))
	w('\n## Order of the first writes (registers both write)')
	common = set(llast) & set(rlast)
	lo = [n for n in lorder if n in common]
	ro = [n for n in rorder if n in common]
	om = difflib.SequenceMatcher(a=lo, b=ro, autojunk=False)
	for op, i1, i2, j1, j2 in om.get_opcodes():
		if op == 'equal':
			continue
		for n in lo[i1:i2]:
			item('order', n, 'earlier or later than in Linux')
	w('\n## Registers Linux reads, R5 never (information)')
	rr = reads(r5)
	for n in sorted(reads(linux) - rr):
		item('read', n, '')

	w('\n## Counts')
	w('SMU message differences: %d' % smu_diffs)
	for kind in ('missing', 'extra', 'value', 'order', 'read'):
		w('%-8s open %4d   expected %4d' % (kind, counts.get(kind, 0),
			explained.get(kind, 0)))
	w('open total (without read): %d' % (smu_diffs + sum(v for k, v in
		counts.items() if k != 'read')))
	return 0


if __name__ == '__main__':
	sys.exit(main())
