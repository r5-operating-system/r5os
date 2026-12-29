#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Reads the memory lines of scripts/linux-layer-root.sh from a serial log.

  python3 scripts/linux-layer-memory.py OUT/serial.log

The first table is the parts that ran again on their own: how much the kernel's
heap and the stacks of its threads grew in each of three equal stretches, in
KiB. Before each number the heap gave back what it could, so a part that grows
in all three may leak. Page tables and files are only in "free".
The second table is the whole system: before the tests, after each round and
after the program was gone.
"""

import re
import sys

LINE = re.compile(
    r"layer memory (\d+): (\d+) ms, free (\d+) KiB, cached (\d+) KiB, "
    r"heap (\d+) KiB, stacks (\d+) KiB, (\d+) teams, (\d+) semaphores, "
    r"(\d+) threads, layer (-?\d+) (-?\d+) (-?\d+), after (.*)")
AGAIN = re.compile(r"again: (.*), (\d+) times")


def main():
    again = {}
    system = []
    with open(sys.argv[1], encoding="utf-8", errors="replace") as log:
        for line in log:
            match = LINE.search(line)
            if not match:
                continue
            *numbers, part = match.groups()
            numbers = [int(number) for number in numbers]
            part = part.strip()
            series = AGAIN.fullmatch(part)
            if series:
                again.setdefault(series[1], []).append(
                    (int(series[2]), numbers))
            elif part in ("no test runs", "all at once"):
                system.append((part, numbers))

    print("%-34s %6s  %-23s %-23s" % (
        "part, KiB per stretch", "times", "heap and stacks", "free"))
    for name, rows in again.items():
        if len(rows) != 4:
            print("%-34s  %d of 4 lines" % (name, len(rows)))
            continue
        used = [numbers[4] + numbers[5] for _, numbers in rows]
        free = [numbers[2] for _, numbers in rows]
        grown = [b - a for a, b in zip(used, used[1:])]
        lost = [b - a for a, b in zip(free, free[1:])]
        print("%-34s %6d  %7d %7d %7d %7d %7d %7d%s" % (
            name, rows[1][0], *grown, *lost,
            "  <- grows every time" if min(grown) > 0 else ""))

    print("\n%6s %9s %9s %9s %8s %7s %6s %11s %8s  %s" % (
        "s", "free", "cached", "heap", "stacks", "round", "teams",
        "semaphores", "threads", "after"))
    for part, n in system:
        print("%6d %9d %9d %9d %8d %7d %6d %11d %8d  %s" % (
            n[1] // 1000, n[2], n[3], n[4], n[5], n[0], n[6], n[7], n[8], part))


if __name__ == "__main__":
    main()
