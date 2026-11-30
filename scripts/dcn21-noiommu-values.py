#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# HDMI round 14: the DML values of Linux WITHOUT an IOMMU into R5's replay
# tables (dcn21_plane_1080p60.h, dcn21_pipe_init_1080p60.h).
#
# The mmiotrace R5 replays was made with the AMD IOMMU on. Then the DCHVM
# rIOMMU answers, dc's DML runs with HostVM on, and its outputs assume
# page-table fetches through the host IOMMU (Linux v6.12:
# get_meta_and_pte_attr() dpte_group_bytes 512 instead of 2048, so
# DPTE_GROUP_SIZE log2 - 6 = 3 instead of 5; CalculatePrefetchSchedule()
# HostVMInefficiencyFactor and HostVMDynamicLevels in the VM and row fetch
# times, so VSTARTUP, the prefetch lines, the TTU and the watermarks).
# R5 has no IOMMU driver, so the rIOMMU never answers. Linux booted with
# amd_iommu=off (generated/hdmi-research/linux-state-noiommu/) shows a
# picture with the other DML outputs.
#
# For every row of a table whose register is a DML output (the name rule
# below) and whose value differs between the two Linux states, the value
# becomes the no-IOMMU state's. Status bits that differ (HOSTVM_CNTL's
# FIFO and GID status, CNVC update pending, OBUF power state) are not DML
# outputs and are left alone. Earlier writes of the same register in the
# trace (the watermarks before the commit) get the final value too: the
# no-IOMMU intermediate values are not known without a no-IOMMU trace.
#
# Usage: dcn21-noiommu-values.py <regs-state.txt> <linux-state iommu>
#        <linux-state noiommu> <header>... ; rewrites the headers in place,
#        idempotent (a row already changed carries "noiommu" in its comment).

import re
import sys

DML = re.compile(r'(WATERMARK|FRAC_URG_BW|OTG_VSTARTUP_PARAM|'
                 r'VERTICAL_INTERRUPT2_POSITION|REQ_SIZE_CONFIG|'
                 r'VBLANK_PARAMETERS|NOM_PARAMETERS|PREFETCH_SETTINGS|'
                 r'FLIP_PARAMETERS|PER_LINE_DELIVERY|TTU_CNTL|TTU_QOS_WM)')


def load_state(path):
    state = {}
    for line in open(path, errors='replace'):
        p = line.split()
        if len(p) == 3 and p[1].startswith('0x'):
            state[int(p[1], 16)] = int(p[2], 16)
    return state


def main():
    regs, iommu_path, noiommu_path = sys.argv[1:4]
    headers = sys.argv[4:]
    names = {}
    for line in open(regs):
        p = line.split()
        if len(p) >= 2:
            names[int(p[1], 16)] = p[0]
    iommu, noiommu = load_state(iommu_path), load_state(noiommu_path)
    change = {}
    for off, value in noiommu.items():
        name = names.get(off, '')
        if off in iommu and iommu[off] != value and DML.search(name):
            change[off] = value
    row = re.compile(r'^(\s*\{ )(0x[0-9a-f]+)(, \d+, )(0x[0-9a-f]+)(.*)$')
    for path in headers:
        out, changed = [], 0
        for line in open(path, encoding='utf-8', newline=''):
            m = row.match(line.rstrip('\n'))
            if m and int(m.group(2), 16) in change and 'noiommu' not in line:
                off = int(m.group(2), 16)
                old = int(m.group(4), 16)
                new = change[off]
                line = '%s%s%s0x%08x%s noiommu (trace 0x%08x)\n' % (
                    m.group(1), m.group(2), m.group(3), new, m.group(5), old)
                changed += 1
            out.append(line)
        open(path, 'w', encoding='utf-8', newline='').write(''.join(out))
        print('%s: %d rows' % (path, changed))
    for off in sorted(change):
        print('  %-44s 0x%08x' % (names.get(off), change[off]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
