#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""The notification looks in QEMU (R5 and Classic, 29 Nov 2026): screendumps
of the four types, two groups, a progress update through MessageID,
collapse and close, a click, the positions, glass and shadow off, the
themes (R5 and R5 Modern, light and dark) and Classic, on Lavapipe without
the owner; with frame bursts for the slide in and the fade out.

Run in WSL on a private copy of r5-os.image:

  scripts/qemu-notifications.py IMAGE OUT

It copies IMAGE to OUT/notif.image, plants scripts/notifications-guest.sh as
/boot/home/ntest, the settings files in /boot/home/nset/ (flattened
BMessages, written here), a UserBootscript and the radeon_hd settings (the
Lavapipe compositor); boots QEMU, follows the guest's "ntest:" lines, checks
the pixels of each shot against the shot before the notifications, and
copies the syslog and the guest's notes to OUT.
"""

import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import time

sys.stdout.reconfigure(line_buffering=True)

HAIKU = "/home/nickr/r5os/haiku"
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "notifications-guest.sh")

# B_FOLLOW_* of the four corners (InterfaceDefs.h) and B_FOLLOW_NONE (0) for
# "Follow Deskbar"
# View.h: _rule_(top, left, bottom, right); _VIEW_TOP_ 1, _VIEW_LEFT_ 2,
# _VIEW_BOTTOM_ 3, _VIEW_RIGHT_ 4
FOLLOW_LEFT, FOLLOW_RIGHT = (2 << 8) | 2, (4 << 8) | 4
FOLLOW_TOP, FOLLOW_BOTTOM = (1 << 12) | (1 << 4), (3 << 12) | (3 << 4)


def follow(horizontal, vertical):
    return horizontal | vertical


def flatten(fields):
    """A BMessage in Haiku's format ('1FMH'), what 0, fixed-size fields
    only: (name, type, packed bytes)."""
    table = [-1] * 5
    headers = []
    data = b""
    for index, (name, kind, value) in enumerate(fields):
        h = 0
        for ch in name.encode():
            h = ((h << 7) ^ (h >> 24)) & 0xffffffff
            h ^= ch
        h = (h ^ (h << 12)) & 0xffffffff
        slot = h % 5
        if table[slot] < 0:
            table[slot] = index
        else:
            at = table[slot]
            while headers[at][6] >= 0:
                at = headers[at][6]
            headers[at][6] = index
        raw = name.encode() + b"\0"
        headers.append([0x0003, len(raw), kind, 1, len(value), len(data),
                        -1])
        data += raw + value
    out = struct.pack("<IIIiiiiiiIII5i", 0x31464D48, 0, 0x0001, -1, -1, -1,
                      -1, -1, -1, len(data), len(fields), 5, *table)
    for flags, length, kind, count, size, offset, nxt in headers:
        out += struct.pack("<HHIIIIi", flags, length, kind, count, size,
                           offset, nxt)
    return out + data


def tc(code):
    return struct.unpack(">I", code.encode())[0]


def settings(position, style):
    return flatten([
        ("auto-start", tc("BOOL"), b"\1"),
        ("timeout", tc("LONG"), struct.pack("<i", 10)),
        ("width", tc("FLOT"), struct.pack("<f", 300.0)),
        ("icon size", tc("LONG"), struct.pack("<i", 32)),
        ("notification position", tc("LONG"), struct.pack("<i", position)),
        ("style", tc("LONG"), struct.pack("<i", style)),
    ])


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

    def move(self, x, y):
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x",
                                     "value": int(x * 32767 / self.width)}},
            {"type": "abs", "data": {"axis": "y",
                                     "value": int(y * 32767 / self.height)}}])

    def click(self, x, y):
        self.move(x, y)
        time.sleep(0.4)
        for down in (True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"button": "left", "down": down}}])
            time.sleep(0.1)

    def dump(self, path, wait=0.3):
        self.call("screendump", filename=path)
        time.sleep(wait)
        with open(path, "rb") as f:
            head = f.read(32).split()
        self.width, self.height = int(head[1]), int(head[2])


def to_png(ppm):
    try:
        from PIL import Image
        Image.open(ppm).save(ppm[:-4] + ".png")
        os.remove(ppm)
        return ppm[:-4] + ".png"
    except Exception as error:  # keep the PPM
        print("png:", error)
        return ppm


def changed(base, shot, box):
    """How many pixels in box differ from base by more than 24."""
    try:
        from PIL import Image, ImageChops
        a = Image.open(base).convert("RGB").crop(box)
        b = Image.open(shot).convert("RGB").crop(box)
        diff = ImageChops.difference(a, b).convert("L")
        return sum(1 for v in diff.getdata() if v > 24)
    except Exception as error:
        print("compare:", error)
        return -1


def main():
    args = sys.argv[1:]
    if len(args) != 2:
        print(__doc__)
        return 2
    source, out = args
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "notif.image")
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
        "radeon_hd": "gpu_compositor_lavapipe true\n",
        "kernel": "syslog_time_stamps true\nsyslog_max_size 4M\n",
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/ntest"
                          " > /boot/home/ntest.txt 2>&1 &\n",
        "ntest": guest,
    }
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as f:
            f.write(text)
    sets = {
        "r5-lr": settings(follow(FOLLOW_RIGHT, FOLLOW_BOTTOM), 0),
        "r5-ll": settings(follow(FOLLOW_LEFT, FOLLOW_BOTTOM), 0),
        "r5-ur": settings(follow(FOLLOW_RIGHT, FOLLOW_TOP), 0),
        "r5-ul": settings(follow(FOLLOW_LEFT, FOLLOW_TOP), 0),
        "r5-deskbar": settings(0, 0),
        "classic-lr": settings(follow(FOLLOW_RIGHT, FOLLOW_BOTTOM), 1),
    }
    for name, data in sets.items():
        with open(os.path.join(stage, name), "wb") as f:
            f.write(data)
    drivers = "myfs/home/config/settings/kernel/drivers"
    boot = "myfs/home/config/settings/boot"
    planted = {
        drivers + "/radeon_hd": "radeon_hd",
        drivers + "/kernel": "kernel",
        boot + "/UserBootscript": "UserBootscript",
        "myfs/home/ntest": "ntest",
        "myfs/home/config/settings/system/notifications": "r5-lr",
    }
    for name in sets:
        planted["myfs/home/nset/" + name] = name
    commands = ["mkdir myfs/home/config/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot, "mkdir myfs/home/config/settings/system",
                "mkdir myfs/home/nset"]
    for target, name in planted.items():
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write the image")
        return 1
    got = bfs(image, ["cat " + boot + "/UserBootscript"])
    if "ntest" not in got:
        print(got)
        print("FAIL the UserBootscript is not in the image")
        return 1
    print("planted")

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-notifications",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial, "-qmp", "unix:%s,server,nowait"
        % qmp_path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    result = 1
    shots = {}
    frames = {}
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        seen = 0
        next_enter = time.time() + 30
        started = False
        deadline = time.time() + 900
        while time.time() < deadline:
            time.sleep(0.2)
            try:
                with open(serial, errors="replace") as f:
                    lines = [l.strip() for l in f if "ntest:" in l]
            except OSError:
                lines = []
            if not started and time.time() >= next_enter:
                qmp.key("ret")
                next_enter = time.time() + 15
            for line in lines[seen:]:
                seen += 1
                words = line[line.index("ntest:") + 6:].split()
                if not words:
                    continue
                print(" ".join(words))
                kind = words[0]
                if kind == "start":
                    started = True
                    deadline = time.time() + 2400
                elif kind == "shot":
                    ppm = os.path.join(out, words[1] + ".ppm")
                    qmp.dump(ppm)
                    shots[words[1]] = to_png(ppm)
                elif kind == "burst" and len(words) >= 3:
                    # frames as fast as QMP gives them, with their times
                    start = time.time()
                    with open(os.path.join(out, "burst-%s.txt" % words[1]),
                              "w") as notes:
                        for i in range(int(words[2])):
                            ppm = os.path.join(out, "burst-%s-%02d.ppm"
                                               % (words[1], i))
                            qmp.dump(ppm, wait=0.0)
                            notes.write("%02d %.0f ms\n"
                                        % (i, (time.time() - start) * 1000))
                elif kind == "frame" and len(words) >= 5:
                    frames[len(frames)] = [int(float(v)) for v in words[1:5]]
                elif kind == "click" and len(words) >= 3:
                    qmp.click(float(words[1]), float(words[2]))
                elif kind == "done":
                    result = 0
                    deadline = 0
                    break
        if result != 0:
            print("FAIL the guest did not finish")
            ppm = os.path.join(out, "last.ppm")
            qmp.dump(ppm)
            to_png(ppm)
        qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()

    # the bursts to PNG
    for name in sorted(os.listdir(out)):
        if name.startswith("burst-") and name.endswith(".ppm"):
            to_png(os.path.join(out, name))

    # pixel checks: each notification shot against the shot without one,
    # in the corner where the card sits (the lower right unless named)
    base = shots.get("base-dark")
    if base is not None:
        try:
            from PIL import Image
            w, h = Image.open(base).size
        except Exception:
            w, h = 1024, 768
        corners = {"ll": (0, h - 200, 340, h), "ur": (w - 340, 0, w, 200),
                   "ul": (0, 0, 340, 200)}
        for name, path in sorted(shots.items()):
            if name.startswith("base"):
                continue
            box = (w - 340, h - 200, w, h)
            for key, corner in corners.items():
                if name.endswith("pos-" + key):
                    box = corner
            if name.endswith("pos-deskbar"):
                box = (0, 0, w, h)
            count = changed(base, path, box)
            print("check %-28s changed pixels %d %s" % (name, count,
                  "ok" if count > 2000 else "LOW"))

    text = bfs(image, ["cp myfs/system/var/log/syslog :%s/syslog.txt" % out,
                       "cp myfs/home/ntest.txt :%s/ntest.txt" % out,
                       "cp myfs/home/ntests/notes.txt :%s/notes.txt" % out])
    try:
        with open(os.path.join(out, "syslog.txt"), errors="replace") as f:
            syslog = f.read()
        for line in syslog.splitlines():
            if ("crash" in line or "debugger" in line
                    or "notification" in line.lower()
                    or "animation open" in line or "animation close" in line):
                print("syslog:", line)
    except OSError:
        print("no syslog")
    return result


if __name__ == "__main__":
    raise SystemExit(main())
