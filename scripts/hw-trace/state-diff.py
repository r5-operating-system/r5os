#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# R5's display state against Linux's, register by register
# (docs/HARDWARE-BRINGUP.md, "State dump"; HDMI round 14).
#
# Linux: state/linux-state-<n>.txt from state-dump.py ("<name> 0x<off>
# 0x<value>"). R5: radeon_hd_dcn_state_before / _after from the radeon_hd
# accelerant with "dcn_state_dump true" ("0x<off> 0x<value>", "# " notes,
# "reading" for a read that never finished). Both read the same list,
# regs-state.txt from state-regs.py, which names R5's offsets here.
#
# Output, grouped by block (the name up to the first "_" after its
# instance number):
#   differ      read by both, other value
#   moving      differ too, but a counter or status that changes by itself
#               (frame counts, positions, CRCs, the SMU mailbox): listed
#               apart, not counted as a difference
#   linux only  read by Linux, not by R5 (gated off in R5, or R5's dump
#               stopped)
#   r5 only     read by R5, not by Linux
# A register both read twice keeps its last value.
#
# Usage: state-diff.py <regs-state.txt> <linux-state.txt> <r5-state>
#        [--only REGEX] [--out FILE]

import argparse
import re
import sys

MOVING = re.compile(r'(FRAME_COUNT|_POSITION|_STATUS_POSITION|CRC\d?_|_CRC_|'
                    r'COUNTER|TIMESTAMP|C2PMSG|_STATUS$|_STATUS_|VLINE|'
                    r'_DEBUG|FLIP_INT|_INT_STATUS|_PENDING|MSG_?\d|_TIMER|'
                    r'SURFACE_EARLIEST_INUSE|_INUSE)')


# Status registers that are not noise: power and clock state.
KEEP = re.compile(r'(PG_STATUS|CLK_CNTL|CLOCK_CONTROL|_CONTROL$|DCHUBP_CNTL)')


def block_of(name):
    m = re.match(r'^([A-Za-z_]+?\d*)_', name)
    return m.group(1) if m else name


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('regs')
    ap.add_argument('linux')
    ap.add_argument('r5')
    ap.add_argument('--only', help='only names matching this regex')
    ap.add_argument('--out')
    a = ap.parse_args()

    names = {}
    for line in open(a.regs):
        p = line.split()
        if len(p) >= 2:
            names[int(p[1], 16)] = p[0]

    linux = {}
    for line in open(a.linux, errors='replace'):
        p = line.split()
        if len(p) == 3 and p[1].startswith('0x') and p[2].startswith('0x'):
            linux[int(p[1], 16)] = int(p[2], 16)

    r5, notes, unfinished = {}, [], None
    for line in open(a.r5, errors='replace'):
        line = line.rstrip('\n')
        if not line.strip():
            continue
        if line.startswith('#'):
            notes.append(line[2:])
            continue
        p = line.split()
        if len(p) == 2 and p[1] == 'reading':
            unfinished = int(p[0], 16)
        elif len(p) == 2:
            r5[int(p[0], 16)] = int(p[1], 16)
        elif len(p) == 3 and p[1].startswith('0x'):
            # a Linux state as the second file (Linux against Linux)
            r5[int(p[1], 16)] = int(p[2], 16)

    only = re.compile(a.only) if a.only else None
    groups = {}

    def add(kind, off, text):
        name = names.get(off, '0x%05x' % off)
        if only and not only.search(name):
            return
        groups.setdefault(kind, {}).setdefault(block_of(name), []).append(
            '%-48s 0x%05x %s' % (name, off, text))

    for off in sorted(set(linux) | set(r5)):
        name = names.get(off, '')
        if off in linux and off in r5:
            if linux[off] != r5[off]:
                kind = ('moving' if MOVING.search(name)
                        and not KEEP.search(name) else 'differ')
                add(kind, off, 'linux 0x%08x r5 0x%08x' % (linux[off], r5[off]))
        elif off in linux:
            add('linux only', off, 'linux 0x%08x' % linux[off])
        else:
            add('r5 only', off, 'r5 0x%08x' % r5[off])

    out = open(a.out, 'w', newline='\n') if a.out else sys.stdout
    out.write('# linux %s: %d registers; r5 %s: %d registers\n'
              % (a.linux, len(linux), a.r5, len(r5)))
    if unfinished is not None:
        out.write('# R5\'s dump did not finish: it hung reading %s 0x%05x\n'
                  % (names.get(unfinished, '?'), unfinished))
    for n in notes:
        out.write('# r5: %s\n' % n)
    for kind in ('differ', 'moving', 'linux only', 'r5 only'):
        blocks = groups.get(kind, {})
        total = sum(len(v) for v in blocks.values())
        out.write('\n== %s: %d registers in %d blocks\n' % (kind, total,
                                                           len(blocks)))
        for block in sorted(blocks):
            lines = blocks[block]
            out.write('-- %s (%d)\n' % (block, len(lines)))
            if kind in ('linux only', 'r5 only') and len(lines) > 8:
                lines = lines[:4] + ['... %d more' % (len(lines) - 4)]
            for line in lines:
                out.write('   %s\n' % line)
    return 0


if __name__ == '__main__':
    sys.exit(main())
