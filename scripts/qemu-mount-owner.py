#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Who owns a USB stick (#4946), in QEMU on a private copy of r5-os.image.

Run in WSL:

  1. copies IMAGE to OUT/mo.image, makes three FAT USB sticks with mtools
     (STICKA, STICKB, STICKC) and plants, with bfs_shell,
     scripts/mount-owner-root.sh (a system launch job, root) and
     scripts/mount-owner-user.sh (started by the UserBootscript in the
     session of the person who signs in);
  2. boots QEMU (KVM, usb-tablet, serial to OUT/serial.log, QMP) and follows
     the guest's "mo:" lines: "plug NAME" plugs that stick in (usb-storage),
     "shot NAME" is a screendump, "key NAME" a key on QEMU's own keyboard;
  3. stops its own QEMU, copies the syslog to OUT and deletes the image copy
     and the sticks. It never stops another QEMU.

Usage: scripts/qemu-mount-owner.py IMAGE OUT
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import time

sys.stdout.reconfigure(line_buffering=True)

HAIKU = "/home/nickr/r5os/haiku"
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STICKS = ("STICKA", "STICKB", "STICKC")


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


def read_text(name):
    with open(os.path.join(ROOT, "scripts", name), newline="") as handle:
        return handle.read().replace("\r\n", "\n")


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    source, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "mo.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)

    print("copying", source)
    shutil.copyfile(source, image)
    sticks = {}
    for label in STICKS:
        path = os.path.join(out, label.lower() + ".img")
        with open(path, "wb") as handle:
            handle.truncate(32 * 1024 * 1024)
        subprocess.run(["mformat", "-i", path, "-T", "65536", "-h", "64",
                        "-s", "32", "-v", label, "::"], check=True)
        sticks[label] = path

    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    files = {
        "kernel": "syslog_time_stamps true\nsyslog_max_size 4M\n",
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/mouser"
                          " > /tmp/mouser.txt 2>&1 &\n",
        "mouser": read_text("mount-owner-user.sh"),
        "moroot": read_text("mount-owner-root.sh"),
        "root-job": "job x-vnd.R5OS-mount-owner-test {\n"
                    "\tlaunch /bin/sh /boot/home/moroot\n"
                    "\ton initial_volumes_mounted\n"
                    "}\n",
    }
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as f:
            f.write(text)
    drivers = "myfs/home/config/settings/kernel/drivers"
    boot = "myfs/home/config/settings/boot"
    planted = {
        drivers + "/kernel": "kernel",
        boot + "/UserBootscript": "UserBootscript",
        "myfs/home/mouser": "mouser",
        "myfs/home/moroot": "moroot",
        "myfs/system/settings/launch/mount-owner-test": "root-job",
    }
    commands = ["mkdir myfs/home/config/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot, "mkdir myfs/system/settings/launch"]
    for target, name in planted.items():
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write the image")
        return 1
    if "moroot" not in bfs(image, ["cat myfs/system/settings/launch/"
                                   "mount-owner-test"]):
        print("FAIL the launch job is not in the image")
        return 1
    print("planted")

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-mount-owner",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial, "-qmp", "unix:%s,server,nowait"
        % qmp_path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    result = 1
    failures = 0
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        seen = 0
        deadline = time.time() + 1500
        while time.time() < deadline:
            time.sleep(0.3)
            try:
                with open(serial, errors="replace") as f:
                    lines = [l.strip() for l in f if "mo:" in l]
            except OSError:
                lines = []
            for line in lines[seen:]:
                seen += 1
                words = line[line.index("mo:") + 3:].split()
                if not words:
                    continue
                print(" ".join(words))
                kind = words[0]
                if kind == "FAIL":
                    failures += 1
                elif kind == "plug" and len(words) >= 2:
                    label = words[1]
                    node = "stick" + label[-1].lower()
                    print("  blockdev-add", qmp.call(
                        "blockdev-add", driver="raw", **{"node-name": node},
                        file={"driver": "file",
                              "filename": sticks[label]}))
                    print("  device_add", qmp.call(
                        "device_add", driver="usb-storage", id="usb" + node,
                        drive=node, removable=True))
                elif kind == "shot" and len(words) >= 2:
                    path = os.path.join(out, words[1] + ".ppm")
                    qmp.dump(path)
                    to_png(path)
                elif kind == "key" and len(words) >= 2:
                    qmp.key(words[1])
                elif kind == "done":
                    result = 0 if failures == 0 else 1
                    deadline = 0
                    break
        if seen == 0 or deadline != 0:
            print("FAIL the guest did not finish")
            qmp.dump(os.path.join(out, "last.ppm"))
            to_png(os.path.join(out, "last.ppm"))
        qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()

    bfs(image, ["cp myfs/system/var/log/syslog :%s/syslog.txt" % out])
    os.remove(image)
    for path in sticks.values():
        os.remove(path)
    shutil.rmtree(stage, ignore_errors=True)
    print("failures:", failures)
    return result


if __name__ == "__main__":
    raise SystemExit(main())
