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
/boot/home/users/user/ntest, the settings files in /boot/home/users/user/nset/ (flattened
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
import r5_try_image

sys.stdout.reconfigure(line_buffering=True)

HAIKU = os.path.expanduser("~/r5os/haiku")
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


def plain(path):
    """True for a screen of nearly one colour."""
    try:
        from PIL import Image
        colors = Image.open(path).convert("RGB").resize((64, 40)).getcolors(
            4096)
        return colors is not None and len(colors) < 8
    except Exception:
        return False


def card_box(base, shot, threshold=40):
    """Where the card is: the rows and columns with more than 20 pixels
    that differ from base by more than threshold (the pointer and the
    clock change fewer), or None."""
    try:
        from PIL import Image, ImageChops
        a = Image.open(base).convert("RGB")
        b = Image.open(shot).convert("RGB")
        diff = ImageChops.difference(a, b).convert("L")
        w, h = diff.size
        data = diff.load()
        cols = [0] * w
        rows = [0] * h
        for y in range(h):
            for x in range(w):
                # the Deskbar, also when it grows by a running program
                if x > w - 250 and y < 200:
                    continue
                if data[x, y] > threshold:
                    cols[x] += 1
                    rows[y] += 1
        xs = [x for x in range(w) if cols[x] > 20]
        ys = [y for y in range(h) if rows[y] > 20]
        if not xs or not ys:
            return None
        return (xs[0], ys[0], xs[-1], ys[-1])
    except Exception as error:
        print("compare:", error)
        return None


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
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/users/user/ntest"
                          " > /boot/home/users/user/ntest.txt 2>&1 &\n",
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
    drivers = "myfs/system/settings/kernel/drivers"
    boot = "myfs/home/users/user/config/settings/boot"
    planted = {
        drivers + "/radeon_hd": "radeon_hd",
        drivers + "/kernel": "kernel",
        boot + "/UserBootscript": "UserBootscript",
        "myfs/home/users/user/ntest": "ntest",
    }
    for name in sets:
        planted["myfs/home/users/user/nset/" + name] = name
    commands = ["mkdir myfs/system/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot,
                "mkdir myfs/home/users/user/nset"]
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
    boxes = {}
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
                    lines = [l.strip() for l in f
                             if "ntest:" in l and l.endswith("\n")]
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
                    # a base must show the desktop (not a screen of one
                    # colour while the session draws): try again for 30 s
                    tries = 0
                    while words[1].startswith("base") and tries < 15                             and plain(shots[words[1]]):
                        time.sleep(2)
                        qmp.dump(ppm)
                        shots[words[1]] = to_png(ppm)
                        tries += 1
                    if len(words) >= 3 and words[2] in shots:
                        box = card_box(shots[words[2]], shots[words[1]])
                        boxes[words[1]] = box
                        print("card %-26s %s" % (words[1], box))
                elif kind == "burst" and len(words) >= 3:
                    # a frame every 40 ms, with its time
                    start = time.time()
                    with open(os.path.join(out, "burst-%s.txt" % words[1]),
                              "w") as notes:
                        for i in range(int(words[2])):
                            ppm = os.path.join(out, "burst-%s-%02d.ppm"
                                               % (words[1], i))
                            qmp.dump(ppm, wait=0.0)
                            notes.write("%02d %.0f ms\n"
                                        % (i, (time.time() - start) * 1000))
                            time.sleep(max(0.0, start + (i + 1) * 0.04
                                           - time.time()))
                elif kind == "clickcard" and len(words) >= 4:
                    ppm = os.path.join(out, "click.ppm")
                    qmp.dump(ppm)
                    now = to_png(ppm)
                    box = card_box(shots.get(words[1], now), now, 60) \
                        if words[1] in shots else None
                    if box is None:
                        print("clickcard: no card")
                        continue
                    dx, dy = float(words[2]), float(words[3])
                    x = box[2] + dx if dx < 0 else box[0] + dx
                    y = box[3] + dy if dy < 0 else box[1] + dy
                    print("clickcard %s at %.0f %.0f" % (box, x, y))
                    qmp.click(x, y)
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

    # the pixel check: a card in each shot, in the right place
    try:
        from PIL import Image
        w, h = Image.open(shots["base-dark"]).size
    except Exception:
        w, h = 1280, 800
    for name, box in sorted(boxes.items()):
        if box is None:
            print("check %-26s no card FAIL" % name)
            continue
        left, top, right, bottom = box
        where = ("l" if left < w / 2 else "r") + ("t" if top < h / 2 else "b")
        want = {"pos-ll": "lb", "pos-ul": "lt", "pos-ur": "rt",
                "pos-deskbar": "rt",
                # the click closes the card and opens StyledEdit at the
                # upper left: that window is what this shot finds
                "clicked": "lt"}
        expect = "rb"
        for key, value in want.items():
            if name.endswith(key):
                expect = value
        size = (right - left + 1, bottom - top + 1)
        print("check %-26s card %s %dx%d %s" % (name, where, size[0],
              size[1], "ok" if where == expect else "FAIL want " + expect))

    text = bfs(image, ["cp myfs/system/var/log/syslog :%s/syslog.txt" % out,
                       "cp myfs/home/users/user/ntest.txt :%s/ntest.txt" % out,
                       "cp myfs/home/users/user/ntests/notes.txt :%s/notes.txt" % out,
                       "cp myfs/home/users/user/ntests/teams.txt :%s/teams.txt" % out])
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
