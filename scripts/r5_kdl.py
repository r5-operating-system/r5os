# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The kernel debugger of a guest in QEMU, for the test scripts: stops the
kernel from the keyboard and writes down what every thread waits for."""

import os
import re
import time


def kdl_type(call, text):
    """Types a line into the kernel debugger on the PS/2 keyboard."""
    keys = {" ": "spc", "\n": "ret", "-": "minus", ".": "dot"}
    for char in text + "\n":
        call("send-key", keys=[{"type": "qcode",
                                "data": keys.get(char, char)}],
             **{"hold-time": 20})
        time.sleep(0.03)


def kdl_dump(call, serial, out, label, teams=()):
    """The guest hangs but the kernel runs: Alt+SysRq+D stops it in the
    kernel debugger (ps2_keyboard.cpp, debug.cpp "Keyboard Requested
    Halt."), which lists the threads; every thread that waits for a mutex
    or a rwlock, every lock holder and every running thread that is not
    an idle thread gets a backtrace, and so does every thread of the programs
    in `teams`. The text goes to kdl-<label>.log."""
    start = os.path.getsize(serial)
    call("send-key", keys=[{"type": "qcode", "data": "alt"},
                           {"type": "qcode", "data": "sysrq"},
                           {"type": "qcode", "data": "d"}])
    time.sleep(3)

    def read():
        with open(serial, errors="replace") as f:
            f.seek(start)
            return f.read()

    if "Kernel Debugging Land" not in read():
        return "the kernel debugger did not start (Alt+SysRq+D)"
    def command(text, timeout=30):
        """Types a command and returns its output, up to the next prompt."""
        mark = len(read())
        kdl_type(call, text)
        end = time.time() + timeout
        while time.time() < end:
            output = read()[mark:]
            if output.rstrip().endswith("kdebug>") \
                    and output.count("kdebug>") >= 1 \
                    and len(output.strip()) > len(text) + 8:
                return output
            time.sleep(0.5)
        return read()[mark:] + "\n(no prompt after %d s)\n" % timeout

    command("paging off")
    listing = command("threads", 60)
    waiting = re.findall(r"^0x[0-9a-f]+\s+(\d+)\s+\S+\s+(mutex|rwlock)\s+"
                         r"(0x[0-9a-f]+)", listing, re.M)
    running = [m.group(1) for m in re.finditer(
        r"^0x[0-9a-f]+\s+(\d+)\s+running\s.*$", listing, re.M)
        if "idle thread" not in m.group(0)]
    threads = [thread for thread, kind, lock in waiting] + running
    for kind, lock in sorted({(kind, lock) for _, kind, lock in waiting}):
        threads += re.findall(r"holder:\s+(\d+)",
                              command("%s %s" % (kind, lock)))
    listed = command("teams") if teams else ""
    for team, name in re.findall(r"^0x[0-9a-f]+\s+(\d+)\s+\S+\s+(.*?)\s*$",
                                 listed, re.M):
        if any(wanted in name for wanted in teams):
            threads += re.findall(r"^0x[0-9a-f]+\s+(\d+)\s",
                                  command("threads %s" % team), re.M)
    most = 64 if teams else 16
    done = []
    for thread in threads:
        if thread in done or thread in ("0", "-1") or len(done) >= most:
            continue
        done.append(thread)
        command("bt %s" % thread)
    path = os.path.join(out, "kdl-%s.log" % label)
    with open(path, "w") as f:
        f.write(read())
    return "kernel debugger: %d threads wait for a lock, %d run; " \
        "backtraces in %s" % (len(waiting), len(running), path)
