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
after the program was gone. The third is there after the run with only the
buffers: "free" at each step, and which programs came and went meanwhile. The
page tables of a program are in "free" only, and come back when it ends.
"""

import re
import sys

LINE = re.compile(
    r"layer memory (\d+): (\d+) ms, free (\d+) KiB, cached (\d+) KiB, "
    r"heap (\d+) KiB, stacks (\d+) KiB, (\d+) teams, (\d+) semaphores, "
    r"(\d+) threads, layer (-?\d+) (-?\d+) (-?\d+), after (.*)")
AGAIN = re.compile(r"again: (.*), (\d+) times")
PROGRAM = re.compile(
    r"layer program (\d+): \d+ threads, \d+ semaphores, (.*)")


def print_steps(steps):
    print("\n%6s %9s %8s %9s %8s %9s  %s" % (
        "s", "free", "change", "cached", "change", "heap", "step"))
    before = None
    programs = None
    for step in steps:
        if isinstance(step, dict):
            if programs is not None:
                for sign, one, other in (("+", step, programs),
                                         ("-", programs, step)):
                    for team in sorted(set(one) - set(other)):
                        print("%55s %s %s" % ("", sign, one[team]))
            programs = step
            continue
        text, n = step
        before = before or n
        print("%6d %9d %+8d %9d %+8d %9d  %s" % (
            n[1] // 1000, n[2], n[2] - before[2], n[3], n[3] - before[3],
            n[4], "%s%s" % (text, " (%d)" % n[0] if n[0] else "")))
        before = n


def main():
    again = {}
    system = []
    steps = []
    with open(sys.argv[1], encoding="utf-8", errors="replace") as log:
        for line in log:
            match = PROGRAM.search(line)
            if match:
                # each list starts with the kernel
                if match[1] == "1":
                    steps.append({})
                if steps and "linux_layer_run" not in match[2]:
                    steps[-1][int(match[1])] = match[2].strip()
                continue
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
            elif part.startswith("mark: "):
                steps.append((part[6:], numbers))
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

    if any(isinstance(step, tuple) for step in steps):
        print_steps(steps)


if __name__ == "__main__":
    main()
