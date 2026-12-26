#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Answer the Godot G2 test's "ask" lines from the host (distro/godot/test/g2).

Usage: godot-g2-drive.py [--prefix godot-gN] <serial-log> <qmp-socket> [<shot-dir>]

QEMU must run with "-serial file:<serial-log>", "-qmp unix:<qmp-socket>,
server,nowait" and a usb-tablet (absolute pointer). The guest runs
distro/godot/test/g2/run-g2.sh; every "godot-g2: ask ..." line it puts in
the serial log is done here, in order:
  key COMBO         QEMU qcodes joined by +, e.g. alt+c
  hold COMBO MS     the same, held MS milliseconds (the key repeats)
  move X Y W H      the pointer to screen pixel X, Y of a W x H screen
  button NAME       left, right or middle: down, then up
  dblclick NAME     two clicks, 80 ms apart
  wheel up|down     one step of the wheel
  shot NAME         screendump to <shot-dir>/NAME.png
  done              stop
The other verbs (clip-read, clip-write, ime-*) are run-g2.sh's own.
--prefix answers another test's lines instead, e.g. "godot-g6: ask ..."
(step G6, distro/godot/test/g6). Uses the
Qmp class of scripts/qemu-aomi.py (a Unix socket: run it in WSL, next to
QEMU); does not start or stop QEMU.
"""

import importlib.util
import os
import sys
import time


def _qemu_aomi():
    here = os.path.dirname(os.path.abspath(__file__))
    spec = importlib.util.spec_from_file_location(
        "qemu_aomi", os.path.join(here, "qemu-aomi.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _abs(value, size):
    return int(value * 32767 / max(size - 1, 1))


def _button(qmp, name, down):
    qmp.call("input-send-event", {"events": [
        {"type": "btn", "data": {"down": down, "button": name}}]})


def _do(qmp, words, shots):
    verb = words[0]
    if verb == "key" and len(words) > 1:
        qmp.keys(words[1])
    elif verb == "hold" and len(words) > 2:
        qmp.call("send-key", {
            "keys": [{"type": "qcode", "data": name}
                     for name in words[1].split("+")],
            "hold-time": int(words[2])})
    elif verb == "move" and len(words) > 4:
        x, y, width, height = (int(w) for w in words[1:5])
        qmp.call("input-send-event", {"events": [
            {"type": "abs", "data": {"axis": "x", "value": _abs(x, width)}},
            {"type": "abs", "data": {"axis": "y", "value": _abs(y, height)}}]})
    elif verb == "button" and len(words) > 1:
        _button(qmp, words[1], True)
        time.sleep(0.1)
        _button(qmp, words[1], False)
    elif verb == "dblclick" and len(words) > 1:
        for _ in range(2):
            _button(qmp, words[1], True)
            time.sleep(0.04)
            _button(qmp, words[1], False)
            time.sleep(0.08)
    elif verb == "wheel" and len(words) > 1:
        name = "wheel-up" if words[1] == "up" else "wheel-down"
        _button(qmp, name, True)
        time.sleep(0.05)
        _button(qmp, name, False)
    elif verb == "shot" and len(words) > 1:
        qmp.shot(os.path.join(shots, words[1] + ".ppm"))
    else:
        return False
    return True


def main():
    args = sys.argv[1:]
    prefix = "godot-g2"
    if len(args) >= 2 and args[0] == "--prefix":
        prefix = args[1]
        args = args[2:]
    if len(args) < 2:
        print(__doc__)
        return 2
    serial, socket_path = args[0], args[1]
    shots = os.path.abspath(args[2]) if len(args) > 2 else os.getcwd()
    ask = prefix + ": ask "
    os.makedirs(shots, exist_ok=True)
    module = _qemu_aomi()
    qmp = module.Qmp(socket_path)
    seen = 0
    deadline = time.time() + 1800
    while time.time() < deadline:
        time.sleep(0.2)
        try:
            with open(serial, errors="replace") as handle:
                lines = [line.strip() for line in handle
                         if ask in line and line.endswith("\n")]
        except OSError:
            lines = []
        for line in lines[seen:]:
            seen += 1
            words = line[line.index(ask) + len(ask):].split()
            if not words:
                continue
            if words[0] == "done":
                print("done", flush=True)
                return 0
            if _do(qmp, words, shots):
                print("did", " ".join(words), flush=True)
    print("timeout", flush=True)
    return 1


if __name__ == "__main__":
    sys.exit(main())
