#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Linux's display state against Linux's own CPU writes (HDMI round 14):
# a register whose state differs from the last value amdgpu wrote in the
# mmiotrace was changed by something else (the DMCUB firmware, the SMU, the
# hardware's status bits). Those values never reach R5 through a replay of
# the trace. Also lists the registers amdgpu never wrote whose state is not
# zero (the firmware's or the hardware's own setting).
# Usage: state-vs-trace.py <regs-state.txt> <linux-state.txt> <trace.txt>
#        [--only REGEX]

import re
import sys


def main():
    regs, state_path, trace_path = sys.argv[1:4]
    only = None
    if '--only' in sys.argv:
        only = re.compile(sys.argv[sys.argv.index('--only') + 1])
    names = {}
    for line in open(regs):
        p = line.split()
        if len(p) >= 2:
            names[int(p[1], 16)] = p[0]
    state = {}
    for line in open(state_path, errors='replace'):
        p = line.split()
        if len(p) == 3 and p[1].startswith('0x'):
            state[int(p[1], 16)] = int(p[2], 16)
    written = {}
    for line in open(trace_path, errors='replace'):
        p = line.split()
        if len(p) < 6 or p[0] != 'W' or p[3] != '31':
            continue
        off = int(p[4], 16) - 0xd0500000
        if off in state:
            written[off] = int(p[5], 16)
    changed, unwritten = [], []
    for off in sorted(state):
        name = names.get(off, '0x%05x' % off)
        if only and not only.search(name):
            continue
        if off in written:
            if written[off] != state[off]:
                changed.append('%-48s 0x%05x wrote 0x%08x state 0x%08x' % (
                    name, off, written[off], state[off]))
        elif state[off] != 0:
            unwritten.append('%-48s 0x%05x state 0x%08x' % (name, off,
                                                             state[off]))
    print('== state differs from amdgpu\'s last write: %d' % len(changed))
    for line in changed:
        print('   ' + line)
    print('\n== never written by amdgpu, not zero: %d' % len(unwritten))
    for line in unwritten:
        print('   ' + line)
    return 0


if __name__ == '__main__':
    sys.exit(main())
