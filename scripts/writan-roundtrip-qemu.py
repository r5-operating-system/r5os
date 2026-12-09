#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Boot a private image copy and round-trip Word samples through Writan.

Every .docx and .odt in <samples> is opened in Writan, saved as DOCX and as ODT, and
both are opened again (scripts/writan-roundtrip-guest.sh). The files Writan
saved (q-<name>.docx and q-<name>.odt, through File > Save as) are
copied to <out-dir>/up, where writan-docx-samples.ps1 -Check
-CheckDir finds them. Does not call scripts/run-qemu-r5.sh and does not
stop another QEMU. The image copy and the stage are removed at the end.

Usage: writan-roundtrip-qemu.py <image> <out-dir> <samples>

R5_WRITAN_GUEST names another guest script (writan-review-guest.sh), and
R5_WRITAN_TEST a WritanHostileTest binary, planted with the hostile set in
/boot/home/users/user/hostile. R5_WRITAN_TOOL plants WritanGuestTool. R5_WRITAN_SIGNIN_SHOT=<name>
takes a screendump of Sign in before the first Enter. The samples may
be .docx, .odt, .rtf and .png.
"""

import glob
import importlib.util
import os
import shutil
import subprocess
import sys
import time
import r5_try_image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec = importlib.util.spec_from_file_location(
    "writan_hostile", os.path.join(ROOT, "scripts", "writan-hostile-qemu.py"))
hostile = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(hostile)
GUEST = os.environ.get("R5_WRITAN_GUEST",
    os.path.join(ROOT, "scripts", "writan-roundtrip-guest.sh"))
TEST = os.environ.get("R5_WRITAN_TEST", "")
TOOL = os.environ.get("R5_WRITAN_TOOL", "")
# A name: a screendump of Sign in, right before the first Enter.
SIGNIN_SHOT = os.environ.get("R5_WRITAN_SIGNIN_SHOT", "")


def pointer(qmp, x, y):
    ax = int(float(x) * 32767 / (hostile.SCREEN_W - 1))
    ay = int(float(y) * 32767 / (hostile.SCREEN_H - 1))
    qmp.call("input-send-event", {"events": [
        {"type": "abs", "data": {"axis": "x", "value": ax}},
        {"type": "abs", "data": {"axis": "y", "value": ay}}]})


def button(qmp, down):
    qmp.call("input-send-event", {"events": [
        {"type": "btn", "data": {"down": down, "button": "left"}}]})


def key(qmp, name, down):
    qmp.call("input-send-event", {"events": [
        {"type": "key", "data": {"down": down, "key": {
            "type": "qcode", "data": name}}}]})


def slow_drag(qmp, x1, y1, x2, y2):
    # A drag a person makes: press, a short wait, small steps, a wait over
    # the target, release.
    pointer(qmp, x1, y1)
    time.sleep(0.3)
    button(qmp, True)
    time.sleep(0.3)
    for step in range(1, 21):
        pointer(qmp, float(x1) + (float(x2) - float(x1)) * step / 20,
                float(y1) + (float(y2) - float(y1)) * step / 20)
        time.sleep(0.08)
    time.sleep(0.6)
    button(qmp, False)
def shoot_when_drawn(qmp, path, limit=180):
    """A screendump at path of Sign in once it is drawn: a screen that is
    neither black nor the boot splash (almost all white, its icons light up
    one by one) and stays the same for 5 seconds. After limit seconds the
    screen is taken as it is."""
    from PIL import Image
    probe = path + ".probe.ppm"
    last = None
    end = time.time() + limit
    while time.time() < end:
        qmp.call("screendump", {"filename": probe})
        time.sleep(0.5)
        try:
            with Image.open(probe) as image:
                small = image.convert("L").resize((64, 40))
                data = bytes(small.getdata())
        except OSError:
            data = None
        if (data is not None and max(data) > 40
                and sum(data) / len(data) < 225 and data == last):
            break
        last = data
        time.sleep(4.5)
    if os.path.exists(probe):
        os.remove(probe)
    qmp.shot(path)


# Characters of a file name as QEMU key codes; letters and digits are
# their own.
KEYS = {"-": "minus", ".": "dot", "_": "shift+minus"}


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    source = sys.argv[1]
    out = os.path.abspath(sys.argv[2])
    samples = sorted(sum((glob.glob(os.path.join(sys.argv[3], pattern))
        for pattern in ("*.docx", "*.odt", "*.rtf", "*.png")), []))
    up = os.path.join(out, "up")
    os.makedirs(up, exist_ok=True)
    image = os.path.join("/tmp", "writan-roundtrip.image")
    stage = os.path.join("/tmp", "writan-roundtrip-stage")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join("/tmp", "writan-roundtrip-qmp.sock")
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
    with open(os.path.join(stage, "UserBootscript"), "w",
              newline="\n") as handle:
        handle.write("#!/bin/sh\n/bin/sh /boot/home/users/user/writantest &\n")
    boot = "myfs/home/users/user/config/settings/boot"
    cmds = [
        "mkdir myfs/home/users/user/config/settings",
        "mkdir " + boot,
        "mkdir myfs/home/users/user/rt",
        "rm " + boot + "/UserBootscript",
        "rm myfs/home/users/user/writantest",
        "cp :%s/writantest myfs/home/users/user/writantest" % stage,
        "cp :%s/UserBootscript %s/UserBootscript" % (stage, boot),
    ]
    for sample in samples:
        cmds.append("cp :%s myfs/home/users/user/rt/%s"
                    % (sample, os.path.basename(sample)))
    if TOOL:
        cmds += ["rm myfs/home/users/user/WritanGuestTool",
                 "cp :%s myfs/home/users/user/WritanGuestTool" % TOOL]
    if TEST:
        cmds += ["mkdir myfs/home/users/user/hostile", "rm myfs/home/users/user/WritanHostileTest",
                 "cp :%s myfs/home/users/user/WritanHostileTest" % TEST]
        for name in sorted(os.listdir(hostile.HOSTILE)):
            cmds.append("cp :%s/%s myfs/home/users/user/hostile/%s"
                        % (hostile.HOSTILE, name, name))
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(hostile.bfs, image, stage)
    text = hostile.bfs(image, cmds)
    if "Unmounting FS failed" in text:
        print(text[-2000:])
        return 1
    print("planted", len(samples), "samples")
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-writan-roundtrip",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "3072",
        "-smp", "4", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL,
        stderr=open(os.path.join(out, "qemu.err"), "w"))
    code = 1
    done = False
    try:
        qmp = None
        for _ in range(200):
            try:
                qmp = hostile.Qmp(qmp_path)
                break
            except OSError:
                time.sleep(0.1)
        if qmp is None:
            print("FAIL qmp")
            return 1
        seen = 0
        started = False
        signin_shot = SIGNIN_SHOT
        next_enter = time.time() + 25
        deadline = time.time() + 2400
        while time.time() < deadline:
            time.sleep(0.4)
            if not started and time.time() >= next_enter:
                if signin_shot:
                    shoot_when_drawn(qmp,
                        os.path.join(out, signin_shot + ".ppm"))
                    signin_shot = ""
                qmp.keys("ret")
                next_enter = time.time() + 20
            try:
                with open(serial, errors="replace") as handle:
                    text = handle.read()
                if not text.endswith("\n"):
                    cut = text.rfind("\n")
                    text = text[:cut + 1] if cut >= 0 else ""
                lines = [line.strip() for line in text.splitlines()
                         if "writan" in line.lower()
                         or "runtime_loader" in line
                         or "Error" in line or "error" in line]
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
                if words[0] == "start":
                    started = True
                elif words[0] == "shot" and len(words) > 1:
                    qmp.shot(os.path.join(out, words[1] + ".ppm"))
                elif words[0] == "key" and len(words) > 1:
                    qmp.keys(words[1])
                elif words[0] == "click" and len(words) > 2:
                    qmp.click(words[1], words[2],
                              words[3] if len(words) > 3 else None)
                elif words[0] == "drag" and len(words) > 4:
                    qmp.drag(words[1], words[2], words[3], words[4])
                elif words[0] == "slowdrag" and len(words) > 4:
                    slow_drag(qmp, words[1], words[2], words[3], words[4])
                elif words[0] == "move" and len(words) > 2:
                    pointer(qmp, words[1], words[2])
                elif words[0] == "press" and len(words) > 2:
                    pointer(qmp, words[1], words[2])
                    time.sleep(0.2)
                    button(qmp, True)
                elif words[0] == "release":
                    button(qmp, False)
                elif words[0] == "keydown" and len(words) > 1:
                    key(qmp, words[1], True)
                elif words[0] == "keyup" and len(words) > 1:
                    key(qmp, words[1], False)
                elif words[0] == "type" and len(words) > 1:
                    for char in words[1]:
                        qmp.keys(KEYS.get(char, char))
                        time.sleep(0.05)
                elif words[0] == "done":
                    done = True
                    deadline = time.time()
            if qemu.poll() is not None:
                break
        code = 0 if started and done else 1
    finally:
        if qemu.poll() is None:
            qemu.terminate()
            try:
                qemu.wait(timeout=20)
            except subprocess.TimeoutExpired:
                qemu.kill()
        # What Writan saved (q-*), out of the image before it goes.
        listing = hostile.bfs(image, ["ls myfs/home/users/user/rt"])
        for name in sorted(set(listing.split())):
            if name.startswith("q-") and (name.endswith(".docx")
                                          or name.endswith(".odt")):
                hostile.bfs(image, ["cp myfs/home/users/user/rt/%s :%s/%s"
                                    % (name, up, name)])
        print("copied out:", sorted(os.listdir(up)))
        if os.path.isfile(image):
            os.remove(image)
        if os.path.isdir(stage):
            shutil.rmtree(stage, ignore_errors=True)
        print("removed image copy")
    return code


if __name__ == "__main__":
    sys.exit(main())
