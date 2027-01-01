#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""The administrator prompt in QEMU (BAdminKit::BAdminRequest), on a private
copy of r5-os.image, without the owner.

Run in WSL:

  1. copies IMAGE to OUT/prompt.image and plants, with bfs_shell,
     scripts/admin-prompt-guest.sh as /boot/home/users/user/aptest and a UserBootscript
     that starts it after Sign in;
  2. boots QEMU (KVM, usb-tablet, serial to OUT/serial.log, QMP), presses
     Enter at Sign in, and follows the guest's "aptest:" lines: "shot NAME"
     is a screendump, "key NAME" a key on QEMU's own keyboard, "click X Y"
     a click with QEMU's tablet;
  3. stops its own QEMU, copies the syslog and the guest's notes to OUT and
     deletes the image copy.

Usage: scripts/qemu-admin-prompt.py IMAGE OUT
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import time
import r5_try_image

sys.stdout.reconfigure(line_buffering=True)

HAIKU = os.path.expanduser("~/r5os/haiku")
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "admin-prompt-guest.sh")


def bfs(image, commands):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, image], input=text, capture_output=True,
                         text=True, timeout=120)
    return run.stdout + run.stderr


class Qmp:
    def __init__(self, path):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        for _ in range(200):
            try:
                self.sock.connect(path)
                break
            except OSError:
                time.sleep(0.1)
        self.file = self.sock.makefile("rw")
        self.file.readline()
        self.call("qmp_capabilities")

    def call(self, command, **arguments):
        message = {"execute": command}
        if arguments:
            message["arguments"] = arguments
        self.file.write(json.dumps(message) + "\n")
        self.file.flush()
        while True:
            reply = json.loads(self.file.readline())
            if "return" in reply or "error" in reply:
                return reply

    def key(self, name):
        self.call("send-key", keys=[{"type": "qcode", "data": name}])

    def click(self, x, y, width=1280, height=800):
        position = [
            {"type": "abs", "data": {"axis": "x",
                                     "value": int(x * 32767 / (width - 1))}},
            {"type": "abs", "data": {"axis": "y",
                                     "value": int(y * 32767 / (height - 1))}}]
        self.call("input-send-event", events=position)
        time.sleep(0.3)
        for down in (True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"down": down, "button": "left"}}])
            time.sleep(0.15)

    def dump(self, path):
        self.call("screendump", filename=path)
        time.sleep(0.3)


def to_png(ppm):
    try:
        from PIL import Image
        Image.open(ppm).save(ppm[:-4] + ".png")
        os.remove(ppm)
    except Exception as error:  # keep the PPM
        print("png:", error)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    source, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "prompt.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)

    print("copying", source)
    shutil.copyfile(source, image)
    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    with open(GUEST, newline="") as f:
        guest = f.read().replace("\r\n", "\n")
    files = {
        "kernel": "syslog_time_stamps true\nsyslog_max_size 4M\n",
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/users/user/aptest"
                          " > /boot/home/users/user/aptest.txt 2>&1 &\n",
        "aptest": guest,
    }
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as f:
            f.write(text)
    drivers = "myfs/system/settings/kernel/drivers"
    boot = "myfs/home/users/user/config/settings/boot"
    planted = {
        drivers + "/kernel": "kernel",
        boot + "/UserBootscript": "UserBootscript",
        "myfs/home/users/user/aptest": "aptest",
    }
    commands = ["mkdir myfs/system/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot]
    for target, name in planted.items():
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write the image")
        return 1
    if "aptest" not in bfs(image, ["cat " + boot + "/UserBootscript"]):
        print("FAIL the UserBootscript is not in the image")
        return 1
    print("planted")

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-admin-prompt",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial, "-qmp", "unix:%s,server,nowait"
        % qmp_path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    result = 1
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        seen = 0
        next_enter = time.time() + 30
        started = False
        deadline = time.time() + 900
        while time.time() < deadline:
            time.sleep(0.3)
            try:
                with open(serial, errors="replace") as f:
                    lines = [l.strip() for l in f
                             if "aptest:" in l and l.endswith("\n")]
            except OSError:
                lines = []
            if not started and time.time() >= next_enter:
                qmp.key("ret")
                next_enter = time.time() + 15
            for line in lines[seen:]:
                seen += 1
                words = line[line.index("aptest:") + 7:].split()
                if not words:
                    continue
                print(" ".join(words))
                kind = words[0]
                if kind == "start":
                    started = True
                    deadline = time.time() + 1200
                elif kind == "shot":
                    path = os.path.join(out, words[1] + ".ppm")
                    qmp.dump(path)
                    to_png(path)
                elif kind == "click" and len(words) >= 3:
                    qmp.click(int(words[1]), int(words[2]))
                elif kind == "key" and len(words) >= 2:
                    qmp.key(words[1])
                elif kind == "done":
                    result = 0
                    deadline = 0
                    break
        if result != 0:
            print("FAIL the guest did not finish")
            qmp.dump(os.path.join(out, "last.ppm"))
            to_png(os.path.join(out, "last.ppm"))
        qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()

    bfs(image, ["cp myfs/system/var/log/syslog :%s/syslog.txt" % out,
                "cp myfs/home/users/user/aptest-out/notes.txt :%s/notes.txt" % out,
                "cp myfs/home/users/user/aptest.txt :%s/aptest.txt" % out])
    os.remove(image)
    shutil.rmtree(stage, ignore_errors=True)
    try:
        with open(os.path.join(out, "syslog.txt"), errors="replace") as f:
            for line in f:
                if ("Login:" in line or "crash" in line
                        or "debugger" in line or "password" in line.lower()):
                    print("syslog:", line.rstrip())
                # the desktop behind the prompt (read_screen_picture())
                if ("no picture of the screen" in line
                        or "picture of the screen is black" in line):
                    print("FAIL the prompt has no picture of the desktop")
                    result = 1
    except OSError:
        print("no syslog")
        result = 1
    return result


if __name__ == "__main__":
    raise SystemExit(main())
