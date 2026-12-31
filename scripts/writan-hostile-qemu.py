#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Boot a private image copy and run the Writan hostile set.

Does not call scripts/run-qemu-r5.sh and does not stop another QEMU.
The image copy and the bfs stage are removed at the end. Logs and
screenshots stay in the output directory.

Usage: writan-hostile-qemu.py <image> <out-dir> <WritanHostileTest> [word.docx]
"""

import json
import re
import os
import shutil
import socket
import subprocess
import sys
import time
import r5_try_image


ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BFS = os.environ.get(
    "R5_BFS_SHELL",
    os.path.expanduser("~/r5os/haiku/generated.x86_64/objects/linux/x86_64/release/"
    "tools/bfs_shell/bfs_shell"))
HOSTILE = os.path.join(ROOT, "distro", "apps", "writan", "test", "hostile")
GUEST = os.path.join(ROOT, "scripts", "writan-guest.sh")
SCREEN_W = 1280
SCREEN_H = 800


def bfs(image, commands):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, image], input=text, capture_output=True,
                         text=True)
    return run.stdout + run.stderr


def to_png(ppm):
    png = os.path.splitext(ppm)[0] + ".png"
    if shutil.which("convert") is None:
        return
    subprocess.run(["convert", ppm, png], check=False)
    if os.path.isfile(png):
        os.remove(ppm)


class Qmp:
    def __init__(self, path):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.connect(path)
        self.file = self.sock.makefile("rw")
        self.file.readline()
        self.call("qmp_capabilities")

    def call(self, command, arguments=None):
        message = {"execute": command}
        if arguments is not None:
            message["arguments"] = arguments
        self.file.write(json.dumps(message) + "\n")
        self.file.flush()
        while True:
            line = self.file.readline()
            if not line:
                return None
            reply = json.loads(line)
            if "return" in reply or "error" in reply:
                return reply

    def keys(self, combo):
        names = combo.split("+")
        self.call("send-key", {"keys": [
            {"type": "qcode", "data": name} for name in names]})

    def type(self, text):
        """Types plain text: lower-case letters, digits, space, '-' and
        a newline, as the kernel debugger's command line needs."""
        names = {" ": "spc", "-": "minus", "\n": "ret"}
        for char in text:
            self.keys(names.get(char, char))
            time.sleep(0.05)

    def click(self, x, y, modifier=None):
        if modifier:
            self.call("input-send-event", {"events": [
                {"type": "key", "data": {"down": True, "key": {
                    "type": "qcode", "data": modifier}}}]})
            time.sleep(0.05)
        ax = int(float(x) * 32767 / (SCREEN_W - 1))
        ay = int(float(y) * 32767 / (SCREEN_H - 1))
        self.call("input-send-event", {"events": [
            {"type": "abs", "data": {"axis": "x", "value": ax}},
            {"type": "abs", "data": {"axis": "y", "value": ay}}]})
        time.sleep(0.15)
        for down in (True, False):
            self.call("input-send-event", {"events": [
                {"type": "btn", "data": {"down": down, "button": "left"}}]})
            time.sleep(0.1)
        if modifier:
            self.call("input-send-event", {"events": [
                {"type": "key", "data": {"down": False, "key": {
                    "type": "qcode", "data": modifier}}}]})

    def drag(self, x1, y1, x2, y2):
        def move(x, y):
            ax = int(float(x) * 32767 / (SCREEN_W - 1))
            ay = int(float(y) * 32767 / (SCREEN_H - 1))
            self.call("input-send-event", {"events": [
                {"type": "abs", "data": {"axis": "x", "value": ax}},
                {"type": "abs", "data": {"axis": "y", "value": ay}}]})
        move(x1, y1)
        time.sleep(0.15)
        self.call("input-send-event", {"events": [
            {"type": "btn", "data": {"down": True, "button": "left"}}]})
        time.sleep(0.1)
        for step in range(1, 6):
            x = float(x1) + (float(x2) - float(x1)) * step / 5
            y = float(y1) + (float(y2) - float(y1)) * step / 5
            move(x, y)
            time.sleep(0.05)
        self.call("input-send-event", {"events": [
            {"type": "btn", "data": {"down": False, "button": "left"}}]})

    def shot(self, path):
        # QEMU writes the dump on the Linux side. A path on /mnt/c is a
        # normal file and is fine; the socket is not.
        self.call("screendump", {"filename": path})
        time.sleep(0.3)
        to_png(path)


def serial_text(serial):
    try:
        with open(serial, errors="replace") as handle:
            return handle.read()
    except OSError:
        return ""


def kdl_command(qmp, serial, command):
    """Runs one kernel debugger command and returns what it printed on the
    serial line. 'q' and a backspace leave a pager prompt, if one came."""
    before = len(serial_text(serial))
    qmp.type(command + "\n")
    time.sleep(3)
    qmp.keys("q")
    qmp.keys("backspace")
    time.sleep(1)
    return serial_text(serial)[before:]


def kdl_dump(qmp, serial, out):
    """After a hang: enter the kernel debugger and write teams, the threads
    of app_server and Writan and their stacks to kdl.txt."""
    qmp.keys("alt+sysrq+d")
    time.sleep(3)
    parts = []
    teams = kdl_command(qmp, serial, "teams")
    parts.append(teams)
    for name in ("app_server", "Writan"):
        found = re.search(r"0x[0-9a-f]+\s+(\d+)\s+0x[0-9a-f]+\s+"
            + name + r"\s*$", teams, re.M)
        if not found:
            continue
        threads = kdl_command(qmp, serial, "threads " + found.group(1))
        parts.append(threads)
        ids = re.findall(r"^0x[0-9a-f]+\s+(\d+)\s", threads, re.M)
        for thread in ids[:40]:
            parts.append(kdl_command(qmp, serial, "bt " + thread))
    with open(os.path.join(out, "kdl.txt"), "w") as handle:
        handle.write("".join(parts))


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    source, out, test = sys.argv[1], os.path.abspath(sys.argv[2]), sys.argv[3]
    word = sys.argv[4] if len(sys.argv) > 4 else ""
    os.makedirs(out, exist_ok=True)
    image = os.path.join("/tmp", "writan-hostile.image")
    stage = os.path.join("/tmp", "writan-hostile-stage")
    serial = os.path.join(out, "serial.log")
    # A Unix socket cannot live on the Windows mount.
    qmp_path = os.path.join("/tmp", "writan-hostile-qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)
    if os.path.isdir(stage):
        shutil.rmtree(stage)
    os.makedirs(stage)
    print("copying", source)
    shutil.copyfile(source, image)
    with open(GUEST, newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "writantest"), "w", newline="\n") as handle:
        handle.write(guest)
    boot = "myfs/home/users/user/config/settings/boot"
    cmds = [
        "mkdir myfs/home/users/user/config/settings",
        "mkdir " + boot,
        "mkdir myfs/home/users/user/hostile",
        "rm " + boot + "/UserBootscript",
        "rm myfs/home/users/user/writantest",
        "rm myfs/home/users/user/WritanHostileTest",
        "cp :%s/writantest myfs/home/users/user/writantest" % stage,
        "cp :%s myfs/home/users/user/WritanHostileTest" % test,
    ]
    with open(os.path.join(stage, "UserBootscript"), "w", newline="\n") as handle:
        handle.write("#!/bin/sh\n/bin/sh /boot/home/users/user/writantest &\n")
    cmds.append("cp :%s/UserBootscript %s/UserBootscript" % (stage, boot))
    for name in sorted(os.listdir(HOSTILE)):
        cmds.append("cp :%s/%s myfs/home/users/user/hostile/%s" % (HOSTILE, name, name))
    if word and os.path.isfile(word):
        cmds.append("cp :%s myfs/home/users/user/hostile/word.docx" % word)
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, cmds)
    if "Unmounting FS failed" in text or "error" in text.lower():
        print(text[-2000:])
        if "Unmounting FS failed" in text:
            return 1
    print("planted")
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-writan",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "3072",
        "-smp", "4", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL,
        stderr=open(os.path.join(out, "qemu.err"), "w"))
    code = 1
    try:
        qmp = None
        for _ in range(200):
            try:
                qmp = Qmp(qmp_path)
                break
            except OSError:
                time.sleep(0.1)
        if qmp is None:
            print("FAIL qmp")
            return 1
        seen = 0
        started = False
        finished = False
        next_enter = time.time() + 25
        deadline = time.time() + int(os.environ.get("R5_WRITAN_DEADLINE", "1800"))
        while time.time() < deadline:
            time.sleep(0.4)
            if not started and time.time() >= next_enter:
                qmp.keys("ret")
                next_enter = time.time() + 20
            try:
                with open(serial, errors="replace") as handle:
                    text = handle.read()
                # The last line may still be growing. Leave it for next time.
                if not text.endswith("\n"):
                    cut = text.rfind("\n")
                    text = text[:cut + 1] if cut >= 0 else ""
                lines = [line.strip() for line in text.splitlines()
                         if "writan" in line.lower() or line.startswith("ok ")
                         or line.startswith("FAIL")
                         or "runtime_loader" in line
                         or "WritanHostile" in line]
            except OSError:
                lines = []
            for line in lines[seen:]:
                seen += 1
                print(line, flush=True)
                if "writan:" not in line:
                    continue
                words = line[line.index("writan:") + len("writan:"):].split()
                if not words:
                    continue
                verb = words[0]
                if verb == "start":
                    started = True
                elif verb == "shot" and len(words) > 1:
                    qmp.shot(os.path.join(out, words[1] + ".ppm"))
                elif verb == "drag" and len(words) > 4:
                    qmp.drag(words[1], words[2], words[3], words[4])
                elif verb == "click" and len(words) > 2:
                    modifier = words[3] if len(words) > 3 else None
                    qmp.click(words[1], words[2], modifier)
                elif verb == "key" and len(words) > 1:
                    qmp.keys(words[1])
                elif verb == "done":
                    finished = True
                    deadline = time.time()
            if qemu.poll() is not None:
                break
        code = 0 if started else 1
        if not finished and qemu.poll() is None:
            # Out of time: keep a picture of where the guest stopped.
            print("timeout", flush=True)
            qmp.shot(os.path.join(out, "timeout.ppm"))
            kdl_dump(qmp, serial, out)
            qmp.shot(os.path.join(out, "kdl.ppm"))
            code = 1
    finally:
        if qemu.poll() is None:
            qemu.terminate()
            try:
                qemu.wait(timeout=20)
            except subprocess.TimeoutExpired:
                qemu.kill()
        if os.path.isfile(image):
            os.remove(image)
        if os.path.isdir(stage):
            shutil.rmtree(stage, ignore_errors=True)
        print("removed image copy")
    return code


if __name__ == "__main__":
    sys.exit(main())
