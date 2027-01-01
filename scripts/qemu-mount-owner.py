#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Who owns a USB stick (#4946), in QEMU on a private copy of r5-os.image.

Run in WSL:

  1. copies IMAGE to OUT/mo.image, makes FAT USB sticks with mtools (STICKA,
     STICKB, STICKC, STICKE) and an exFAT stick with mkfs.exfat (STICKD), and
     plants, with bfs_shell, scripts/mount-owner-root.sh (a system launch
     job, root), scripts/mount-owner-user.sh (started by each person's
     UserBootscript; guest, whose home Login wipes, gets it through su),
     account_fixture (FIXTURE, built by
     scripts/build-stability-tests.sh) and mo-coords (where Sign in's cards
     are; MO_COORDS overrides);
  2. boots QEMU (KVM, usb-tablet, serial to OUT/serial.log, QMP) and follows
     the guest's "mo:" lines: "plug NAME" plugs that stick in (removable
     usb-storage), "shot NAME" is a screendump, "key NAME" a key on QEMU's
     own keyboard, "type TEXT" types letters and digits, "click X Y" clicks
     with QEMU's tablet;
  3. stops its own QEMU, copies the syslog to OUT and deletes the image copy
     and the sticks. It never stops another QEMU.

MKFS_EXFAT names mkfs.exfat (default /tmp/exfatprogs/usr/sbin/mkfs.exfat,
from "apt-get download exfatprogs" and "dpkg -x", or PATH).

Usage: scripts/qemu-mount-owner.py IMAGE OUT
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
FAT_STICKS = ("STICKA", "STICKB", "STICKC", "STICKE")
EXFAT_STICKS = ("STICKD",)
FIXTURE = os.environ.get("FIXTURE",
                         os.path.expanduser("~/r5os/mo-tools/account_fixture"))
# Where Sign in's cards are on a 1280 by 800 screen (three accounts: user,
# nicky, guest), and nicky's password (a test fixture, not a real one).
COORDS = os.environ.get(
    "MO_COORDS",
    "USER_X=740 USER_Y=290 NICKY_X=535 NICKY_Y=290 GUEST_X=535 GUEST_Y=352 "
    "NICKY_PASSWORD=nickytest1")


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

    def type(self, text):
        for char in text:
            self.key(char)
            time.sleep(0.12)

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
    mkfs_exfat = os.environ.get("MKFS_EXFAT")
    if not mkfs_exfat and os.path.exists("/tmp/exfatprogs/usr/sbin/mkfs.exfat"):
        mkfs_exfat = "/tmp/exfatprogs/usr/sbin/mkfs.exfat"
    if not mkfs_exfat:
        mkfs_exfat = shutil.which("mkfs.exfat")
    if not mkfs_exfat:
        print("mkfs.exfat was not found; set MKFS_EXFAT")
        return 1
    if not os.path.exists(FIXTURE):
        print("account_fixture was not found; run "
              "scripts/build-stability-tests.sh or set FIXTURE")
        return 1
    sticks = {}
    for label in FAT_STICKS + EXFAT_STICKS:
        path = os.path.join(out, label.lower() + ".img")
        with open(path, "wb") as handle:
            handle.truncate(32 * 1024 * 1024)
        if label in EXFAT_STICKS:
            subprocess.run([mkfs_exfat, "-q", "-L", label, path], check=True)
        else:
            subprocess.run(["mformat", "-i", path, "-T", "65536", "-h", "64",
                            "-s", "32", "-v", label, "::"], check=True)
        sticks[label] = path

    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    files = {
        "kernel": "syslog_time_stamps true\nsyslog_max_size 4M\n",
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/users/user/mouser"
                          " > /tmp/mouser-user.txt 2>&1 &\n",
        "mo-coords": "".join(word + "\n" for word in COORDS.split()),
        "mouser": read_text("mount-owner-user.sh"),
        "moroot": read_text("mount-owner-root.sh"),
        "root-job": "job x-vnd.R5OS-mount-owner-test {\n"
                    "\tlaunch /bin/sh /boot/home/users/user/moroot\n"
                    "\ton initial_volumes_mounted\n"
                    "}\n",
    }
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as f:
            f.write(text)
    drivers = "myfs/system/settings/kernel/drivers"
    boot = "myfs/home/users/user/config/settings/boot"
    planted = {
        drivers + "/kernel": "kernel",
        boot + "/UserBootscript": "UserBootscript",
        "myfs/home/users/user/mouser": "mouser",
        "myfs/home/users/user/moroot": "moroot",
        "myfs/system/settings/launch/mount-owner-test": "root-job",
        "myfs/home/users/user/mo-coords": "mo-coords",
    }
    commands = ["mkdir myfs/system/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot, "mkdir myfs/system/settings/launch"]
    for target, name in planted.items():
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    commands += ["rm myfs/home/users/user/mofixture",
                 "cp :%s myfs/home/users/user/mofixture" % FIXTURE,
                 "chmod 755 myfs/home/users/user/mofixture"]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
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

    # At most three QEMUs at once on this machine (7 Dec 2026: WSL ran out of
    # memory). Wait for a free place; never stop another session's QEMU.
    while True:
        count = subprocess.run(["pgrep", "-c", "qemu-system"],
                               capture_output=True, text=True).stdout.strip()
        if int(count or "0") < 3:
            break
        print("waiting: %s QEMUs are running" % count)
        time.sleep(30)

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
        deadline = time.time() + 2700
        while time.time() < deadline:
            time.sleep(0.3)
            try:
                with open(serial, errors="replace") as f:
                    lines = [l.strip() for l in f
                             if "mo:" in l and l.endswith("\n")]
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
                elif kind == "type" and len(words) >= 2:
                    qmp.type(words[1])
                elif kind == "click" and len(words) >= 3:
                    qmp.click(int(words[1]), int(words[2]))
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
