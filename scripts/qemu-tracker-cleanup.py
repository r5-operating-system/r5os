#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Tracker clean-up round 1 in QEMU (#3588, #3214, #3493, #3814, and the
crash checks #1873 and #3481), on a private copy of r5-os.image.

  1. copies IMAGE to OUT/tracker.image and plants, with bfs_shell,
     scripts/tracker-cleanup-guest.sh as /boot/home/users/user/trtest, a
     UserBootscript that starts it after Sign in, and a debug_server
     setting that saves a crash report on the Desktop;
  2. boots QEMU (KVM, usb-tablet, serial to OUT/serial.log, QMP), presses
     Enter at Sign in, and follows the guest's "trtest:" lines;
  3. stops its own QEMU and copies the syslog, the guest's notes and any
     crash report to OUT.

Usage: scripts/qemu-tracker-cleanup.py IMAGE OUT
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
# TRTEST_GUEST picks another guest script, such as
# scripts/tracker-conflict-guest.sh.
GUEST = os.environ.get("TRTEST_GUEST") or os.path.join(
    ROOT, "scripts", "tracker-cleanup-guest.sh")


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
        self.width, self.height = 1024, 768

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

    def hold(self, name, down):
        self.call("input-send-event", events=[
            {"type": "key", "data": {"down": down,
                                     "key": {"type": "qcode", "data": name}}}])

    def move(self, x, y):
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x",
                                     "value": int(x * 32767 / self.width)}},
            {"type": "abs", "data": {"axis": "y",
                                     "value": int(y * 32767 / self.height)}}])

    def click(self, x, y, hold=0.1):
        # "click X Y [MS]": MS is how long the button stays down (100 ms
        # if not given; the spinner check #3698 holds it 250 ms)
        self.move(x, y)
        time.sleep(0.4)
        for down in (True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"button": "left", "down": down}}])
            time.sleep(hold if down else 0.1)

    def rclick(self, x, y):
        self.move(x, y)
        time.sleep(0.4)
        for down in (True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"button": "right", "down": down}}])
            time.sleep(0.1)

    def button(self, x, y, down, which="left"):
        # a button down or up at (x, y): a drag of any shape is a "down",
        # "move" lines and an "up" from the guest; "down X Y right" and
        # "up X Y right" use the secondary button (a right-drag)
        self.move(x, y)
        time.sleep(0.3)
        self.call("input-send-event", events=[
            {"type": "btn", "data": {"button": which, "down": down}}])
        time.sleep(0.1)

    def drag(self, x1, y1, x2, y2):
        self.move(x1, y1)
        time.sleep(0.5)
        self.call("input-send-event", events=[
            {"type": "btn", "data": {"button": "left", "down": True}}])
        time.sleep(0.05)
        # a few small steps first: Tracker starts the drag only after the
        # pointer has moved, and must have started it before the release.
        # The first step leaves the 4-pixel radius at once: a press held
        # still for the click speed (0.5 s) is a long press, which opens
        # the context menu, and the release then picks Open.
        for step in range(1, 6):
            self.move(x1 + 3 * step, y1 + 3 * step)
            time.sleep(0.05)
        time.sleep(1.0)
        for step in range(1, 31):
            self.move(x1 + (x2 - x1) * step / 30, y1 + (y2 - y1) * step / 30)
            time.sleep(0.08)
        time.sleep(1.5)
        self.call("input-send-event", events=[
            {"type": "btn", "data": {"button": "left", "down": False}}])
        time.sleep(0.3)
        self.move(x2 + 3, y2 + 3)

    def wheel(self, x, y, notches):
        # QEMU's usb-tablet has a wheel: a press of "wheel-down" (or
        # "wheel-up") is one notch, which Haiku's tablet driver reports as
        # B_MOUSE_WHEEL_CHANGED
        self.move(x, y)
        time.sleep(0.4)
        button = "wheel-down" if notches > 0 else "wheel-up"
        for _ in range(abs(notches)):
            for down in (True, False):
                self.call("input-send-event", events=[
                    {"type": "btn", "data": {"button": button,
                                             "down": down}}])
            time.sleep(0.15)

    def double_click(self, x, y):
        # "dclick X Y": two clicks well inside the click speed (0.5 s);
        # two "click" lines are too far apart for a double-click
        self.move(x, y)
        time.sleep(0.4)
        for down in (True, False, True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"button": "left", "down": down}}])
            time.sleep(0.08)

    def dump(self, path):
        self.call("screendump", filename=path)
        time.sleep(0.3)
        with open(path, "rb") as f:
            head = f.read(32).split()
        self.width, self.height = int(head[1]), int(head[2])


def to_png(ppm):
    try:
        from PIL import Image
        Image.open(ppm).save(ppm[:-4] + ".png")
        os.remove(ppm)
    except Exception as error:  # keep the PPM
        print("png:", error)


def main():
    args = sys.argv[1:]
    if len(args) != 2:
        print(__doc__)
        return 2
    source, out = args
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "tracker.image")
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
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/users/user/trtest"
                          " > /boot/home/users/user/trtest.txt 2>&1 &\n",
        "debug_server": "default_action report\n",
        "trtest": guest,
    }
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as f:
            f.write(text)
    drivers = "myfs/system/settings/kernel/drivers"
    boot = "myfs/home/users/user/config/settings/boot"
    debug = "myfs/home/users/user/config/settings/system/debug_server"
    planted = {
        drivers + "/kernel": "kernel",
        boot + "/UserBootscript": "UserBootscript",
        debug + "/settings": "debug_server",
        "myfs/home/users/user/trtest": "trtest",
    }
    # TRTEST_EXTRA: more files for the guest, separated by ":", each
    # planted as /boot/home/users/user/<name>
    for extra in filter(None, os.environ.get("TRTEST_EXTRA", "").split(":")):
        name = os.path.basename(extra)
        shutil.copyfile(extra, os.path.join(stage, name))
        planted["myfs/home/users/user/" + name] = name
    commands = ["mkdir myfs/system/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot, "mkdir myfs/home/users/user/config/settings/system",
                "mkdir " + debug]
    # TRTEST_ROOT: a script that runs as root once the disks are mounted,
    # before Sign in, from a system launch job: what the signed-in account
    # may not do, such as mounting a test disk
    root = os.environ.get("TRTEST_ROOT")
    if root:
        with open(root, newline="") as f:
            text = f.read().replace("\r\n", "\n")
        with open(os.path.join(stage, "trtest-root"), "w",
                  newline="\n") as f:
            f.write(text)
        with open(os.path.join(stage, "trtest-root-job"), "w",
                  newline="\n") as f:
            f.write("job x-vnd.R5OS-trtest-root {\n"
                    "\tlaunch /bin/sh /boot/home/users/user/trtest-root\n"
                    "\ton initial_volumes_mounted\n"
                    "}\n")
        planted["myfs/home/users/user/trtest-root"] = "trtest-root"
        planted["myfs/system/settings/launch/trtest-root"] = "trtest-root-job"
        commands.append("mkdir myfs/system/settings/launch")
    for target, name in planted.items():
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write the image")
        return 1
    got = bfs(image, ["cat " + boot + "/UserBootscript"])
    if "trtest" not in got:
        print(got)
        print("FAIL the UserBootscript is not in the image")
        return 1
    print("planted")

    # TRTEST_DISKS: more raw disk images, separated by ":", attached as
    # virtio disks after the R5 image (test disks the guest only reads,
    # unless its script says otherwise)
    disks = []
    for disk in filter(None, os.environ.get("TRTEST_DISKS", "").split(":")):
        disks += ["-drive", "file=%s,format=raw,if=virtio" % disk]
    # TRTEST_CDROM: an ISO image in an IDE CD-ROM drive, there from the
    # start, as a disc in a drive (#5433). The guest takes it out with
    # "trtest: eject" and puts it back with "trtest: insert", as a person
    # does after Sign in.
    cdrom = os.environ.get("TRTEST_CDROM")
    if cdrom:
        disks += ["-drive", "id=cd0,file=%s,format=raw,if=ide,index=1,"
                  "media=cdrom,readonly=on" % cdrom]

    # TRTEST_NIC2: the QEMU name of a second network card, such as e1000,
    # with a network of its own (#6580)
    second = os.environ.get("TRTEST_NIC2")
    if second:
        disks += ["-netdev", "user,id=net1",
                  "-device", second + ",netdev=net1"]

    # TRTEST_ECHO=1: 10.0.2.100 port 7 sends back what it gets, for a test
    # that needs an open TCP connection (#6621). QEMU runs "cat" for it.
    echo = ""
    if os.environ.get("TRTEST_ECHO") == "1":
        echo = ",guestfwd=tcp:10.0.2.100:7-cmd:cat"
        disks = [disk + echo if disk == "user,id=net1" else disk
                 for disk in disks]

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-tracker",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        *disks,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-netdev", "user,id=net0" + echo, "-device", "virtio-net-pci,netdev=net0",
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
                # only whole lines: QEMU may be writing the last one
                with open(serial, errors="replace") as f:
                    lines = [l.strip() for l in f
                             if "trtest:" in l and l.endswith("\n")]
            except OSError:
                lines = []
            if not started and time.time() >= next_enter:
                qmp.key("ret")
                next_enter = time.time() + 15
            for line in lines[seen:]:
                seen += 1
                words = line[line.index("trtest:") + 7:].split()
                if not words:
                    continue
                print(" ".join(words))
                kind = words[0]
                if kind == "start":
                    started = True
                    deadline = time.time() + 1800
                elif kind == "shot":
                    path = os.path.join(out, words[1] + ".ppm")
                    qmp.dump(path)
                    to_png(path)
                elif kind == "click" and len(words) >= 3:
                    qmp.click(float(words[1]), float(words[2]),
                              float(words[3]) / 1000 if len(words) >= 4
                              else 0.1)
                elif kind == "move" and len(words) >= 3:
                    qmp.move(float(words[1]), float(words[2]))
                elif kind == "rclick" and len(words) >= 3:
                    qmp.rclick(float(words[1]), float(words[2]))
                elif kind in ("down", "up") and len(words) >= 3:
                    qmp.button(float(words[1]), float(words[2]),
                               kind == "down",
                               "right" if words[3:4] == ["right"] else "left")
                elif kind == "drag" and len(words) >= 5:
                    qmp.drag(*[float(w) for w in words[1:5]])
                elif kind == "wheel" and len(words) >= 4:
                    # "wheel X Y N": N notches at (X, Y), positive is down
                    qmp.wheel(float(words[1]), float(words[2]),
                              int(words[3]))
                elif kind == "key" and len(words) >= 2:
                    qmp.key(words[1])
                elif kind == "keys" and len(words) >= 2:
                    qmp.call("send-key", keys=[{"type": "qcode", "data": k}
                        for k in words[1:]])
                elif kind == "hold" and len(words) >= 3:
                    # "hold QCODE down|up": a key held while the guest
                    # sends "move" or "click" lines (Command over a link)
                    qmp.hold(words[1], words[2] == "down")
                elif kind == "dclick" and len(words) >= 3:
                    qmp.double_click(float(words[1]), float(words[2]))
                elif kind == "eject" and cdrom:
                    print(" ", qmp.call("eject", device="cd0", force=True))
                elif kind == "insert" and cdrom:
                    print(" ", qmp.call("blockdev-change-medium",
                                        device="cd0", filename=cdrom,
                                        format="raw",
                                        **{"read-only-mode": "read-only"}))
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
                "cp myfs/home/users/user/trtest.txt :%s/trtest.txt" % out,
                "cp myfs/home/users/user/trtest-out/notes.txt :%s/notes.txt" % out])
    for n in range(1, 6):
        bfs(image, ["cp myfs/home/users/user/trtest-out/report-%d.txt :%s/report-%d.txt"
                    % (n, out, n)])
        if os.path.exists(os.path.join(out, "report-%d.txt" % n)):
            print("crash report: report-%d.txt" % n)
    try:
        with open(os.path.join(out, "syslog.txt"), errors="replace") as f:
            for line in f:
                if "debug_server" in line or "crash" in line.lower():
                    print("syslog:", line.rstrip())
    except OSError:
        print("no syslog")
    return result


if __name__ == "__main__":
    raise SystemExit(main())
