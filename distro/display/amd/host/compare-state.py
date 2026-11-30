#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
"""Compare the box's end state (state.txt: every register it wrote) with a
Linux register dump of the same laptop (NAME 0xBYTE 0xVALUE).

    compare-state.py <box state.txt> <linux-state.txt> [prefix ...]

Prints, per block (the register name up to the first underscore after the
instance), how many registers match and lists the ones that differ. With
prefixes, only registers whose name starts with one of them.
"""
import re
import sys


def load_box(path):
    regs = {}
    for line in open(path):
        parts = line.split()
        if len(parts) == 2:
            regs[int(parts[0], 16)] = int(parts[1], 16)
    return regs


def load_linux(path):
    regs = {}
    for line in open(path):
        parts = line.split()
        if len(parts) == 3:
            regs.setdefault(int(parts[1], 16), (parts[0], int(parts[2], 16)))
    return regs


def block(name):
    m = re.match(r"([A-Z]+[0-9]*_?[A-Z]*[0-9]*)", name)
    return name.split("_")[0] if not m else m.group(1).split("_")[0]


def main():
    box = load_box(sys.argv[1])
    linux = load_linux(sys.argv[2])
    prefixes = sys.argv[3:]
    blocks = {}
    for byte, (name, value) in sorted(linux.items()):
        if prefixes and not any(name.startswith(p) for p in prefixes):
            continue
        if byte not in box:
            continue
        b = blocks.setdefault(block(name), [0, []])
        if box[byte] == value:
            b[0] += 1
        else:
            b[1].append((name, byte, value, box[byte]))
    same = sum(b[0] for b in blocks.values())
    diff = sum(len(b[1]) for b in blocks.values())
    print("registers both wrote/hold: %d same, %d differ" % (same, diff))
    for name in sorted(blocks):
        s, d = blocks[name]
        print("%-12s same %4d differ %4d" % (name, s, len(d)))
    print()
    for name in sorted(blocks):
        for reg, byte, lv, bv in blocks[name][1]:
            print("%-48s 0x%05x linux 0x%08x box 0x%08x" % (reg, byte, lv, bv))


if __name__ == "__main__":
    main()
