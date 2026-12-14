#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Rebuild the DMUB inbox commands a Linux driver sent, from an mmiotrace
# (docs/HARDWARE-BRINGUP.md). Each write of the inbox write pointer marks one
# 64-byte command; its bytes are the latest writes into the inbox ring.
#
#   dmub-commands.py --trace trace.txt --bar 0xd0500000 \
#       --wptr 0x19d00 --ring 0x82fecb100 [--ring-bytes 0x10000]
#
# --wptr: byte offset of DMCUB_INBOX1_WPTR in the register BAR.
# --ring: physical address of the inbox ring (find it from the byte writes
#   just before a WPTR write: address of the command minus (wptr - 0x40)).
# Output: "time wptr hex bytes" (header: type, sub type, status, size).
import argparse

ap = argparse.ArgumentParser()
ap.add_argument("--trace", required=True)
ap.add_argument("--bar", required=True)
ap.add_argument("--wptr", required=True)
ap.add_argument("--ring", required=True)
ap.add_argument("--ring-bytes", default="0x10000")
a = ap.parse_args()
bar, wreg = int(a.bar, 0), int(a.wptr, 0)
ring, size = int(a.ring, 0), int(a.ring_bytes, 0)

mem = {}
for line in open(a.trace):
    p = line.split()
    if len(p) < 6 or p[0] != "W":
        continue
    addr, width, val = int(p[4], 16), int(p[1]), int(p[5], 16)
    if ring <= addr < ring + size:
        for i in range(width):
            mem[addr + i] = (val >> (8 * i)) & 0xff
    elif addr == bar + wreg:
        start = (val - 0x40) % size
        cmd = bytes(mem.get(ring + start + i, 0) for i in range(64))
        print(p[2], hex(val), cmd[:32].hex(" "))
