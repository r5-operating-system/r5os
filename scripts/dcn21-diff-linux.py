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
	# Round 14: every other difference of stick 69 boot 1 with its reason
	# (docs/DISPLAY-DCN.md, round 14).
	(r'^(DCHUBBUB_ARB_(ALLOW_[A-Z_]+|DATA_URGENCY)_WATERMARK_[A-D]|'
		r'DCHUBBUB_ARB_FRAC_URG_BW_(NOM|FLIP)_[A-D]|'
		r'HUBP[12]_DCHUBP_REQ_SIZE_CONFIG|'
		r'HUBPREQ[12]_(DCN_GLOBAL_TTU_CNTL|DCN_(SURF0|CUR0)_TTU_CNTL1|'
		r'PREFETCH_SETTINGS|VBLANK_PARAMETERS_[01]|FLIP_PARAMETERS_[02]|'
		r'NOM_PARAMETERS_1|PER_LINE_DELIVERY_PRE)|'
		r'OTG1_OTG_VSTARTUP_PARAM|OTG1_OTG_VERTICAL_INTERRUPT2_POSITION)$',
		'value', "round 14: dc's DML values without HostVM (Linux with "
		"amd_iommu=off); this trace was made with the IOMMU on"),
	(r'^MP:MP0_SMN_C2PMSG_', 'missing extra value order',
		"the PSP ring, which R5's kernel drives itself (GFX9 contract)"),
	(r'^MP:MP1_SMN_C2PMSG_(66|82|90)$', 'missing extra value order',
		"the main SMU driver's messages; R5 does not send them, and with "
		"deep sleep and UpdatePmeRestore off (round 14) nothing needs them"),
	(r'^(GC|MMHUB|VCN|SDMA0|NBIO|OSSSYS|HDP|UVD0|MP1|ATHUB|SMUIO|THM|DF|CLK)[:+]',
		'missing extra value order',
		"a GPU block outside the display: R5's kernel sets it itself or "
		"does not use it"),
	(r'^(DP[0234]_|DP_AUX[0234]_|DIG[0234]_|BL_|BL1_|DC_ABM|'
		r'DOMAIN(0|1|6|7|16|17|18)_PG_CONFIG|MPC_OUT[023]_|'
		r'OTG[23]_|ODM[23]_|VTG[023]_|HPD[0234]_|DC_GPIO_(HPD|DDC1|AUX|'
		r'GENERIC)|DC_GENERIC|DC_I2C)', 'missing extra value order',
		"the panel, the other links and their GPIO, AUX and I2C engines "
		"(R5 reads DDC by bit-bang)"),
	(r'^(DP_AUX1_|PHY_AUX_CNTL$)', 'missing extra value order',
		"the AUX engine of the HDMI connector and the AUX PHY: Linux sets "
		"up every AUX engine at init; HDMI does not use AUX (DDC is I2C, "
		"which R5 reads by bit-bang)"),
	(r'^MPC_OCSC_TEST_DEBUG_INDEX$', 'missing extra value order',
		"a debug index register (selects a debug bus), no picture state"),
	(r'^DC_GPIO_DDC2_', 'missing extra value order',
		"R5 reads the HDMI DDC by bit-bang, Linux with the I2C engine"),
	(r'^DMCUB_(REGION|INBOX)', 'value',
		"R5's own DMCUB memory layout and ring position"),
	(r'^DPPCLK_DTO_CTRL$', 'value',
		"the DTO enables of the panel's pipes 0 and 3"),
	(r'^HUBP[12]_DCHUBP_CNTL$', 'value',
		"stick 69: all ones after the core stopped answering (deep sleep 10, "
		"off since round 14)"),
	(r'^OTG1_OTG_GLOBAL_SYNC_STATUS$', 'missing',
		"a status register (Linux writes 1 to clear)"),
]


# Round 14: the other blocks in the same register BAR, named "BLOCK:REG"
# from amdgpu's offset headers with Renoir's IP bases (renoir_ip_offset.h),
# so nothing in a list is a bare byte offset. (block in renoir_ip_offset.h,
# header file, prefix in the names)
OTHER_IPS = [
	('NBIF0', 'nbio_7_0_offset.h', 'NBIO'),
	('MMHUB', 'mmhub_1_0_offset.h', 'MMHUB'),
	('GC', 'gc_9_1_offset.h', 'GC'),
	('GC', 'gc_9_0_offset.h', 'GC'),
	('OSSSYS', 'osssys_4_0_offset.h', 'OSSSYS'),
	('HDP', 'hdp_4_0_offset.h', 'HDP'),
	('MP1', 'mp_12_0_0_offset.h', 'MP'),
	('SMUIO', 'smuio_12_0_0_offset.h', 'SMUIO'),
	('ATHUB', 'athub_1_0_offset.h', 'ATHUB'),
	('THM', 'thm_10_0_offset.h', 'THM'),
	('DF', 'df_3_6_offset.h', 'DF'),
	('SDMA0', 'sdma0_4_1_offset.h', 'SDMA0'),
	('CLK', 'clk_10_0_2_offset.h', 'CLK'),
	('UVD0', 'vcn_2_0_0_offset.h', 'VCN'),
	('MMHUB', 'mmhub_2_0_0_offset.h', 'MMHUB'),
]


def ip_bases(path):
	text = open(path, encoding='utf-8', errors='replace').read()
	bases = {}
	for m in re.finditer(r'static const struct IP_BASE (\w+)_BASE\s*=\s*\{ \{ \{ \{ ([^}]*)\}', text):
		bases[m.group(1)] = [int(x.strip(), 0) for x in m.group(2).split(',')]
	return bases


# The indirect register windows at the start of the BAR (NBIO, soc15).
INDIRECT = {0x00: 'NBIO:MM_INDEX', 0x04: 'NBIO:MM_DATA',
	0x18: 'NBIO:MM_INDEX_HI', 0x38: 'NBIO:PCIE_INDEX2', 0x3c: 'NBIO:PCIE_DATA2'}


def load_other_names(directory, names):
	import os
	bases = ip_bases(os.path.join(directory, 'renoir_ip_offset.h'))
	for byte, n in INDIRECT.items():
		names.setdefault(byte, n)
	# A register in no header: the block whose base is nearest below it.
	segments = sorted((b, ip) for ip, l in bases.items() for b in l
		if 0 <= b < 0x20000)
	names['_segments'] = segments
	for ip, header, prefix in OTHER_IPS:
		path = os.path.join(directory, header)
		if ip not in bases or not os.path.exists(path):
			continue
		text = open(path, encoding='utf-8', errors='replace').read()
		off, idx = {}, {}
		for m in re.finditer(r'#define\s+mm(\w+?)(_BASE_IDX)?\s+(0x[0-9a-fA-F]+|\d+)\b',
				text):
			n, b, v = m.group(1), m.group(2), int(m.group(3), 0)
			if b:
				idx[n] = v
			else:
				off[n] = v
		for n, v in off.items():
			i = idx.get(n)
			if i is None or i >= len(bases[ip]) or bases[ip][i] == 0:
				continue
			byte = (bases[ip][i] + v) * 4
			if byte < 0x80000:
				names.setdefault(byte, '%s:%s' % (prefix, n))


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
	ap.add_argument('--headers', help='a directory with renoir_ip_offset.h and '
		'amdgpu\'s other offset headers (nbio_7_0, mmhub_1_0, gc_9_1, ...), to '
		'name the non-DCN offsets')
	a = ap.parse_args()

	names = load_names(a.offsets)
	if a.headers:
		load_other_names(a.headers, names)
	segments = names.pop('_segments', [])

	def name(off):
		n = names.get(off)
		if n is not None:
			return n
		dword = off // 4
		below = [(b, ip) for b, ip in segments if b <= dword]
		if below:
			b, ip = below[-1]
			return '%s+0x%x' % (ip, dword - b)
		return 'byte_0x%05x' % off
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
