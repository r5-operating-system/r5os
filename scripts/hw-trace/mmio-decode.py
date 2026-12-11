#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Name every register access in a Linux mmiotrace (docs/HARDWARE-BRINGUP.md).
#
#   mmio-decode.py --trace trace.txt --offsets dcn_2_1_0_offset.h \
#       --bases 0x12,0xC0,0x34C0,0x9000,0x2403C00 --bar 0xd0500000 \
#       [--writes-only] [--from 72.55 --to 72.70] > named.txt
#
# --offsets: a Linux asic_reg *_offset.h (mmNAME and mmNAME_BASE_IDX).
# --bases: the IP's segment bases in dwords, from the IP discovery table or
#   the chip's *_ip_offset.h. --bar: the register BAR's physical address,
#   from the trace's MAP lines (the map with the most "R 4" accesses).
# Output: "time R|W byte-offset NAME=value". Unnamed addresses are skipped.
#
#   mmio-decode.py --trace trace.txt --names intel-names.txt --bar 0xe9000000
# --names: a table of "byte-offset NAME" lines instead of --offsets and
#   --bases (Intel: written by intel-regs.py). With --all, an address
#   without a name is printed as "?".
import argparse
import re

ap = argparse.ArgumentParser()
ap.add_argument("--trace", required=True)
ap.add_argument("--offsets")
ap.add_argument("--bases")
ap.add_argument("--names")
ap.add_argument("--all", action="store_true")
ap.add_argument("--bar", required=True)
ap.add_argument("--writes-only", action="store_true")
ap.add_argument("--from", dest="t0", type=float, default=0.0)
ap.add_argument("--to", dest="t1", type=float, default=1e12)
a = ap.parse_args()

bar = int(a.bar, 0)
if a.names:
    names = {}
    for line in open(a.names):
        p = line.split()
        if len(p) == 2:
            names[int(p[0], 0)] = p[1]
else:
    if not (a.offsets and a.bases):
        ap.error("give --names, or --offsets and --bases")
    bases = [int(x, 0) for x in a.bases.split(",")]
    off, idx = {}, {}
    for line in open(a.offsets):
        m = re.match(r"#define\s+(mm\w+?)(_BASE_IDX)?\s+(0x[0-9a-fA-F]+|\d+)", line)
        if m:
            (idx if m.group(2) else off)[m.group(1)] = int(m.group(3), 0)
    names = {(bases[idx[n]] + v) * 4: n[2:] for n, v in off.items()
        if n in idx and idx[n] < len(bases)}

mapid = None
for line in open(a.trace):
    p = line.split()
    if not p:
        continue
    if p[0] == "MAP" and len(p) > 3 and int(p[3], 16) == bar:
        mapid = p[2]
        continue
    if p[0] not in ("R", "W") or len(p) < 6 or p[3] != mapid:
        continue
    if a.writes_only and p[0] != "W":
        continue
    t = float(p[2])
    if t < a.t0 or t > a.t1:
        continue
    o = int(p[4], 16) - bar
    n = names.get(o)
    if n is None and a.all:
        n = "?"
    if n is not None:
        print("%s %s %#x %s=%s" % (p[2], p[0], o, n, p[5]))
