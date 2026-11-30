#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# R5's register access log (radeon_hd_dcn_access, "dcn_access_log true")
# as a state file for state-diff.py: the last value R5 wrote or read at each
# offset, up to the first read of all ones (the core stopped answering; the
# values after it are not the state). HDMI round 14: the boots before R5's
# own state dump only have this.
# Usage: access-to-state.py <radeon_hd_dcn_access> <out> [--all]

import sys


def main():
    src, out = sys.argv[1], sys.argv[2]
    keep_all = '--all' in sys.argv
    state, cut = {}, None
    for line in open(src, errors='replace'):
        p = line.split()
        if len(p) < 6 or p[0] not in ('R', 'W'):
            continue
        off = int(p[4], 16) - 0xd0500000
        val = int(p[5], 16)
        if p[0] == 'R' and val == 0xffffffff and not keep_all:
            cut = '%s 0x%05x at %s s' % (p[0], off, p[2])
            break
        state[off] = val
    with open(out, 'w', newline='\n') as f:
        f.write('# R5 state from the access log %s\n' % src)
        if cut:
            f.write('# cut at the first all-ones read: %s\n' % cut)
        for off in sorted(state):
            f.write('0x%05x 0x%08x\n' % (off, state[off]))
    print('%d registers%s' % (len(state), ', cut at ' + cut if cut else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main())
