#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""One QEMU run for the reuse-fix-a change (and origin/main comparison).

Copies IMAGE to OUT/reuse.image, plants scripts/reuse-fix-a-guest.sh, boots
twice (the guest exercises Users and Accounts, Add account, Change password,
Notifications, and Virtual memory, then reboots to verify Sign in with
password/guest note and persisted settings), and writes PNG shots to OUT.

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
import r5_try_image

sys.stdout.reconfigure(line_buffering=True)

HAIKU = os.path.expanduser("~/r5os/haiku")
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "reuse-fix-a-guest.sh")

SHIFT_MAP = {
    "!": "1", "@": "2", "#": "3", "$": "4", "%": "5",
    "^": "6", "&": "7", "*": "8", "(": "9", ")": "0",
    "_": "minus", "+": "equal", ":": "semicolon", "\"": "apostrophe",
    "<": "comma", ">": "dot", "?": "slash",
}
PLAIN_MAP = {
    " ": "spc", "-": "minus", "=": "equal", ".": "dot",
    ",": "comma", "/": "slash", ";": "semicolon", "'": "apostrophe",
}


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
        self.width, self.height = 1280, 800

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

    def key_combo(self, names):
        self.call("send-key",
                  keys=[{"type": "qcode", "data": n} for n in names])

    def type_text(self, text):
        for ch in text:
            if "a" <= ch <= "z" or "0" <= ch <= "9":
                self.key(ch)
            elif "A" <= ch <= "Z":
                self.key_combo(["shift", ch.lower()])
            elif ch in SHIFT_MAP:
                self.key_combo(["shift", SHIFT_MAP[ch]])
            elif ch in PLAIN_MAP:
                self.key(PLAIN_MAP[ch])
            time.sleep(0.06)

    def move(self, x, y):
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x",
                                     "value": int(x * 32767 / self.width)}},
            {"type": "abs", "data": {"axis": "y",
                                     "value": int(y * 32767 / self.height)}}])

    def click(self, x, y):
        self.move(x, y)
        time.sleep(0.25)
        for down in (True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"button": "left", "down": down}}])
            time.sleep(0.1)

    def dump(self, path):
        self.call("screendump", filename=path)
        time.sleep(0.3)
        with open(path, "rb") as f:
            head = f.read(32).split()
        if len(head) >= 3:
            self.width, self.height = int(head[1]), int(head[2])


def to_png(ppm):
    try:
        from PIL import Image
        Image.open(ppm).save(ppm[:-4] + ".png")
        os.remove(ppm)
    except Exception as error:
        print("png:", error)


def is_signin_screen(ppm_path):
    """Detect when Sign in is drawn (1280x800 with blue R5 backdrop)."""
    try:
        from PIL import Image
        im = Image.open(ppm_path)
        if im.size[0] < 1000 or im.size[1] < 700:
            return False
        r, g, b = im.getpixel((10, 10))[:3]
        # R5 desktop/Sign in backdrop is blue (B > R + 20)
        return b > r + 20 and b > 100
    except Exception:
        return False


def find_card0_box(png_path):
    """Find the bounding box of Card 0's blue selection border on Sign in."""
    from PIL import Image
    im = Image.open(png_path)
    w, h = im.size
    # Card 0 is on the left half of the centered login panel (top card row)
    xs, ys = [], []
    for y in range(int(h * 0.28), int(h * 0.45)):
        for x in range(int(w * 0.30), int(w * 0.52)):
            r, g, b = im.getpixel((x, y))[:3]
            if b > 200 and r < 80 and g > 100:
                xs.append(x)
                ys.append(y)
    if not xs:
        return None
    return min(xs), min(ys), max(xs), max(ys)


def handle_signin_boot2(qmp, out):
    """Capture Sign in with user, Alex (password field), and Guest (note)."""
    qmp.move(10, 10)
    time.sleep(3)
    ppm = os.path.join(out, "signin-user.ppm")
    qmp.dump(ppm)
    to_png(ppm)
    png = os.path.join(out, "signin-user.png")
    print("shot signin-user")

    box = find_card0_box(png)
    if box is not None:
        x0, y0, x1, y1 = box
        cw = x1 - x0
        ch = y1 - y0
        c0 = ((x0 + x1) // 2, (y0 + y1) // 2)
        c1 = (x1 + 8 + cw // 2, (y0 + y1) // 2)
        c2 = ((x0 + x1) // 2, y1 + 8 + ch // 2)
        print("signin cards:", c0, c1, c2)

        # Click Card 1 (Alex) -> BPasswordControl visible
        qmp.click(*c1)
        qmp.move(10, 10)
        time.sleep(2)
        p1 = os.path.join(out, "signin-password.ppm")
        qmp.dump(p1)
        to_png(p1)
        print("shot signin-password")

        # Click Card 2 (Guest) -> BNote (guest note) visible
        qmp.click(*c2)
        qmp.move(10, 10)
        time.sleep(2)
        p2 = os.path.join(out, "signin-guest.ppm")
        qmp.dump(p2)
        to_png(p2)
        print("shot signin-guest")

        # Click Card 0 (user) and sign in
        qmp.click(*c0)
        qmp.move(10, 10)
        time.sleep(1.5)
    else:
        print("WARN: could not locate Card 0 on signin-user.png")

    qmp.key("ret")


def boot(image, out, serial, qmp_path, boot_num):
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
    signed = False
    boot_start = time.time()
    next_poll = boot_start + 14
    next_enter = boot_start + 45
    deadline = boot_start + 300
    result = "timeout"
    probe_ppm = os.path.join(out, "_probe.ppm")

    while time.time() < deadline:
        time.sleep(0.3)
        try:
            with open(serial, errors="replace") as handle:
                lines = [line.strip() for line in handle if "reuse:" in line]
        except OSError:
            lines = []

        now = time.time()
        if not started and not signed and now >= next_poll:
            qmp.dump(probe_ppm)
            if is_signin_screen(probe_ppm):
                if os.path.exists(probe_ppm):
                    os.remove(probe_ppm)
                print("signin detected at %.1fs" % (now - boot_start))
                time.sleep(3)
                if boot_num == 2:
                    handle_signin_boot2(qmp, out)
                else:
                    qmp.move(10, 10)
                    qmp.key("ret")
                signed = True
                next_enter = time.time() + 25
            else:
                next_poll = now + 2

        if not started and now >= next_enter:
            qmp.key("ret")
            signed = True
            next_enter = now + 20

        for line in lines[seen:]:
            seen += 1
            words = line[line.index("reuse:") + 6:].split()
            if not words:
                continue
            print(" ".join(words))
            kind = words[0]
            if kind == "start":
                started = True
                deadline = time.time() + 450
            elif kind == "shot" and len(words) > 1:
                qmp.move(10, 10)
                time.sleep(0.4)
                path = os.path.join(out, words[1] + ".ppm")
                qmp.dump(path)
                to_png(path)
            elif kind == "key" and len(words) > 1:
                qmp.key(words[1])
                time.sleep(0.2)
            elif kind == "type" and len(words) > 1:
                qmp.type_text(" ".join(words[1:]))
                time.sleep(0.2)
            elif kind == "click" and len(words) >= 3:
                qmp.click(int(words[1]), int(words[2]))
                time.sleep(0.3)
            elif kind == "move" and len(words) >= 3:
                qmp.move(int(words[1]), int(words[2]))
                time.sleep(0.2)
            elif kind == "reboot":
                result = "reboot"
                deadline = 0
            elif kind == "done":
                result = "done"
                deadline = 0
    if os.path.exists(probe_ppm):
        os.remove(probe_ppm)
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
        "UserBootscript": "#!/bin/sh\n/bin/sh /boot/home/users/user/reuse-fix-a "
                          "> /boot/home/users/user/reuse-boot.txt 2>&1 &\n",
        "reuse-fix-a": guest,
    }
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as handle:
            handle.write(text)
    drivers = "myfs/system/settings/kernel/drivers"
    boot_dir = "myfs/home/users/user/config/settings/boot"
    commands = ["mkdir myfs/system/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot_dir]
    planted = {
        drivers + "/radeon_hd": "radeon_hd",
        drivers + "/kernel": "kernel",
        boot_dir + "/UserBootscript": "UserBootscript",
        "myfs/home/users/user/reuse-fix-a": "reuse-fix-a",
    }
    for target, name in planted.items():
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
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
    qemu, qmp, result = boot(image, out, serial, qmp_path, 1)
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
    qemu, qmp, result = boot(image, out, serial, qmp_path, 2)
    stop(qemu, qmp)
    bfs(image, [
        "cp myfs/home/users/user/reuse-files.txt :%s/reuse-files.txt" % out,
        "cp myfs/home/users/user/reuse-log.txt :%s/reuse-log.txt" % out,
        "cp myfs/system/var/log/syslog :%s/syslog.txt" % out,
    ])
    print("second boot:", result)
    return 0 if result == "done" else 1


if __name__ == "__main__":
    raise SystemExit(main())
