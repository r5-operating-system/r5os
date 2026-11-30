#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""One QEMU run for the reuse-fix-a change.

Copies IMAGE to OUT/reuse.image, plants scripts/reuse-fix-a-guest.sh, boots
twice (the guest reboots after writing Notifications and Virtual memory),
and writes PNG shots to OUT.

Usage: scripts/qemu-reuse-fix-a.py IMAGE OUT
Run in WSL. Does not touch the shared r5-os.image.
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
GUEST = os.path.join(ROOT, "scripts", "reuse-fix-a-guest.sh")


def bfs(image, commands):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, image], input=text, capture_output=True,
                         text=True, timeout=180)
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
        else:
            raise SystemExit("QMP did not come up")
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
    except Exception as error:
        print("png:", error)


def boot(image, out, serial, qmp_path, signin):
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-reuse-fix-a",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial, "-qmp", "unix:%s,server,nowait"
        % qmp_path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1)
    qmp = Qmp(qmp_path)
    seen = 0
    started = False
    next_enter = time.time() + 25
    signed = False
    deadline = time.time() + 240
    result = "timeout"
    while time.time() < deadline:
        time.sleep(0.3)
        try:
            with open(serial, errors="replace") as handle:
                lines = [line.strip() for line in handle if "reuse:" in line]
        except OSError:
            lines = []
        if signin and not signed and time.time() >= next_enter - 8:
            path = os.path.join(out, "signin.ppm")
            if not os.path.exists(path) and not os.path.exists(
                    path[:-4] + ".png"):
                qmp.dump(path)
                to_png(path)
                print("shot signin")
        if not started and time.time() >= next_enter:
            qmp.key("ret")
            signed = True
            next_enter = time.time() + 20
        for line in lines[seen:]:
            seen += 1
            words = line[line.index("reuse:") + 6:].split()
            if not words:
                continue
            print(" ".join(words))
            kind = words[0]
            if kind == "start":
                started = True
                deadline = time.time() + 400
            elif kind == "shot" and len(words) > 1:
                path = os.path.join(out, words[1] + ".ppm")
                qmp.dump(path)
                to_png(path)
            elif kind == "key" and len(words) > 1:
                qmp.key(words[1])
            elif kind == "reboot":
                result = "reboot"
                deadline = 0
            elif kind == "done":
                result = "done"
                deadline = 0
    return qemu, qmp, result


def stop(qemu, qmp):
    try:
        qmp.call("quit")
    except Exception:
        pass
    try:
        qemu.wait(timeout=40)
    except subprocess.TimeoutExpired:
        qemu.kill()


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    source, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "reuse.image")
    print("copying", source)
    shutil.copyfile(source, image)
    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    with open(GUEST, newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    files = {
        "radeon_hd": "gpu_debug true\n",
        "kernel": "syslog_time_stamps true\nsyslog_max_size 4M\n",
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/reuse-fix-a "
                          "> /boot/home/reuse-boot.txt 2>&1 &\n",
        "reuse-fix-a": guest,
    }
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as handle:
            handle.write(text)
    drivers = "myfs/home/config/settings/kernel/drivers"
    boot_dir = "myfs/home/config/settings/boot"
    commands = ["mkdir myfs/home/config/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot_dir]
    planted = {
        drivers + "/radeon_hd": "radeon_hd",
        drivers + "/kernel": "kernel",
        boot_dir + "/UserBootscript": "UserBootscript",
        "myfs/home/reuse-fix-a": "reuse-fix-a",
    }
    for target, name in planted.items():
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write the image")
        return 1
    print("planted")

    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)
    qemu, qmp, result = boot(image, out, serial, qmp_path, True)
    stop(qemu, qmp)
    if result != "reboot":
        print("FAIL first boot ended with", result)
        return 1
    print("rebooting")
    time.sleep(2)
    if os.path.exists(serial):
        os.remove(serial)
    if os.path.exists(qmp_path):
        os.remove(qmp_path)
    qemu, qmp, result = boot(image, out, serial, qmp_path, True)
    stop(qemu, qmp)
    bfs(image, [
        "cp myfs/home/reuse-files.txt :%s/reuse-files.txt" % out,
        "cp myfs/home/reuse-log.txt :%s/reuse-log.txt" % out,
        "cp myfs/system/var/log/syslog :%s/syslog.txt" % out,
    ])
    print("second boot:", result)
    return 0 if result == "done" else 1


if __name__ == "__main__":
    raise SystemExit(main())
