#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
"""MEASUREMENT ONLY: the numbers of scripts/qemu-app-server-link.py.

Reads the serial log of that run and prints, per scenario (the stretch
between "stab: begin NAME" and "stab: end NAME"), the link counters of the
measurement build: per team the flushes, bytes, time in write_port, round
trips and their wait, the port reads and their copy time, CPU time; the
reply codes by name; app_server's window threads (batches, messages,
lock, dispatch and redraw time, the costliest message codes); and the
compositor's 10 s report lines (gpu_debug) of that stretch.

Usage: app-server-link-report.py SERIAL_LOG [ServerProtocol.h] > report.md
"""

import collections
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROTOCOL = os.path.join(ROOT, "distro", "rest", "headers", "private", "app",
                        "ServerProtocol.h")
NUM = r"(-?\d+)"


def code_names(path):
    """The AS_ enum: AS_GET_DESKTOP is 0, AS_REGISTER_INPUT_SERVER = 1."""
    names = {}
    value = -1
    inside = False
    for line in open(path, encoding="utf-8", errors="replace"):
        text = line.split("//")[0].strip()
        if not inside:
            if text.startswith("enum {"):
                inside = True
            continue
        if text.startswith("}"):
            break
        match = re.match(r"(AS_\w+)\s*(=\s*(\d+))?\s*,?$", text)
        if not match:
            continue
        value = int(match.group(3)) if match.group(3) else value + 1
        names[value] = match.group(1)
    return names


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    names = code_names(sys.argv[2] if len(sys.argv) > 2 else PROTOCOL)
    scenario = None
    order = []
    link = collections.defaultdict(lambda: collections.defaultdict(
        lambda: collections.Counter()))
    team_names = {}
    replies = collections.defaultdict(lambda: collections.defaultdict(
        lambda: [0, 0]))
    server = collections.defaultdict(collections.Counter)
    codes = collections.defaultdict(lambda: collections.defaultdict(
        lambda: [0, 0]))
    syslog = collections.defaultdict(list)
    other = collections.defaultdict(list)
    for raw in open(sys.argv[1], errors="replace"):
        line = raw.strip()
        begin = re.search(r"stab: begin (\S+)", line)
        if begin:
            scenario = begin.group(1)
            order.append(scenario)
            continue
        if re.search(r"stab: end (\S+)", line):
            scenario = None
            continue
        sys_line = re.search(r"stab: syslog (\S+) (.*)", line)
        if sys_line:
            syslog[sys_line.group(1)].append(sys_line.group(2))
            continue
        if scenario is None:
            continue
        m = re.search(r"r5link team=(\d+) name=(\S+) (.*)", line)
        if m:
            team = int(m.group(1))
            team_names[team] = m.group(2)
            for key, value in re.findall(r"(\w+)=" + NUM, m.group(3)):
                link[scenario][team][key] += int(value)
            continue
        m = re.search(r"r5reply team=(\d+)((?: \d+:\d+:\d+)+)", line)
        if m:
            team = int(m.group(1))
            for code, count, wait in re.findall(r"(\d+):(\d+):(\d+)",
                                                m.group(2)):
                slot = replies[scenario][(team, int(code))]
                slot[0] += int(count)
                slot[1] += int(wait)
            continue
        m = re.search(r"r5srv (.*)", line)
        if m:
            for key, value in re.findall(r"(\w+)=" + NUM, m.group(1)):
                server[scenario][key] += int(value)
            continue
        m = re.search(r"r5code((?: \d+:\d+:\d+)+)", line)
        if m:
            for code, count, us in re.findall(r"(\d+):(\d+):(\d+)",
                                              m.group(1)):
                slot = codes[scenario][int(code)]
                slot[0] += int(count)
                slot[1] += int(us)
            continue
        if "stab:" in line:
            other[scenario].append(line[line.index("stab:"):])

    for name in order:
        print("## %s\n" % name)
        print("| team | flushes | KiB | write_port us | round trips | "
              "reply wait us | port reads | read copy us | CPU ms |")
        print("|---|---|---|---|---|---|---|---|---|")
        teams = link[name]
        for team in sorted(teams, key=lambda t: -teams[t]["fl"]):
            c = teams[team]
            print("| %s (%d) | %d | %.0f | %d | %d | %d | %d | %d | %.0f |" % (
                team_names.get(team, "?"), team, c["fl"], c["flB"] / 1024,
                c["wrUs"], c["rfl"], c["rwUs"], c["rd"], c["rdUs"],
                c["cpuUs"] / 1000))
        rows = sorted(replies[name].items(), key=lambda kv: -kv[1][1])
        if rows:
            print("\nRound trips by request (team, code, count, total wait):\n")
            print("| team | request | count | wait us | us each |")
            print("|---|---|---|---|---|")
            for (team, code), (count, wait) in rows[:15]:
                print("| %s | %s | %d | %d | %.0f |" % (
                    team_names.get(team, str(team)),
                    names.get(code, str(code)), count, wait,
                    wait / count if count else 0))
        s = server[name]
        if s:
            print("\napp_server window threads: batches %d, messages %d, "
                  "lock wait %d us, dispatch %d us, redraws %d (%d us)\n" % (
                      s["batches"], s["msgs"], s["lockUs"], s["dispUs"],
                      s["redraws"], s["redrawUs"]))
            rows = sorted(codes[name].items(), key=lambda kv: -kv[1][1])
            print("| message | count | dispatch us | us each |")
            print("|---|---|---|---|")
            for code, (count, us) in rows[:15]:
                print("| %s | %d | %d | %.1f |" % (
                    names.get(code, str(code)), count, us,
                    us / count if count else 0))
        if syslog[name]:
            print("\nCompositor report lines (10 s windows, gpu_debug):\n")
            print("```")
            for text in syslog[name]:
                if re.search(r"compose median|draw median|draw cpu median|"
                             r"team cpu|frame interval|input latency|"
                             r"draw profile runs|draw profile ops", text):
                    print(text)
            print("```")
        if other[name]:
            print("\nGuest lines:\n")
            print("```")
            for text in other[name]:
                print(text)
            print("```")
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
