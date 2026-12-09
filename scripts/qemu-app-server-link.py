#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
"""MEASUREMENT ONLY: one QEMU boot for docs/design/APP-SERVER-LINK.md.

Works on a private copy of the image and never stops another QEMU. Plants
scripts/app-server-link-guest.sh as the UserBootscript job, window_stress
(scripts/build-stability-tests.sh) and the radeon_hd settings for Skia on
Lavapipe under the compositor with the 10 s reports (gpu_debug). Does the
mouse and keyboard work the guest asks for on the serial line:

  stab: shot NAME                 screendump to OUT/NAME.ppm
  stab: click X Y                 left click
  stab: wheel X Y SECONDS HZ      the wheel down (2 s) and up (2 s), in turns
  stab: type SECONDS              letters, spaces and Enter, 15 per second
  stab: resize X Y SECONDS        drag that corner in circles of 120 pixels

The serial log (OUT/serial.log) has the counters of the measurement build.

Usage: qemu-app-server-link.py IMAGE OUT TESTS
"""

import importlib.util
import math
import os
import shutil
import subprocess
import sys
import time
import r5_try_image

sys.stdout.reconfigure(line_buffering=True)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec = importlib.util.spec_from_file_location(
    "stab", os.path.join(ROOT, "scripts", "qemu-stability-tests.py"))
stab = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(stab)
W, H = stab.W, stab.H
RADEON = "gpu_draw true\ngpu_compositor_lavapipe true\ngpu_debug true\n"


def move(qmp, x, y):
    qmp.call("input-send-event", events=[
        {"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / W)}},
        {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / H)}}])


def button(qmp, name, down):
    qmp.call("input-send-event", events=[
        {"type": "btn", "data": {"button": name, "down": down}}])


def wheel(qmp, x, y, seconds, hz):
    move(qmp, x, y)
    time.sleep(0.2)
    start = time.time()
    while time.time() - start < seconds:
        name = "wheel-down" if int(time.time() - start) % 4 < 2 else "wheel-up"
        button(qmp, name, True)
        button(qmp, name, False)
        time.sleep(1 / hz)


def type_keys(qmp, seconds):
    keys = list("thequickbrownfoxjumpsoverthelazydog")
    start = time.time()
    n = 0
    while time.time() - start < seconds:
        if n % 40 == 39:
            key = "ret"
        elif n % 6 == 5:
            key = "spc"
        else:
            key = keys[n % len(keys)]
        qmp.call("send-key", keys=[{"type": "qcode", "data": key}])
        n += 1
        time.sleep(1 / 15)


def resize(qmp, x0, y0, seconds):
    move(qmp, x0, y0)
    time.sleep(0.3)
    button(qmp, "left", True)
    seconds -= seconds % 3
    start = time.time()
    while time.time() - start < seconds:
        a = (time.time() - start) * 2 * math.pi / 3
        move(qmp, x0 - 120 + 120 * math.cos(a), y0 + 120 * math.sin(a))
        time.sleep(1 / 120)
    move(qmp, x0, y0)
    time.sleep(0.5)
    button(qmp, "left", False)


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    source, out, tests = sys.argv[1:4]
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "link.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)
    shutil.copyfile(source, image)

    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    with open(os.path.join(ROOT, "scripts", "app-server-link-guest.sh"),
              newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "stabtest"), "w", newline="\n") as handle:
        handle.write(guest)
    with open(os.path.join(stage, "UserBootscript"), "w",
              newline="\n") as handle:
        # LINK_ARGS: e.g. "edit", only the StyledEdit scenarios
        handle.write("#!/bin/sh\n/bin/sh /boot/home/users/user/stabtest %s "
                     "> /boot/home/users/user/stabtest.txt 2>&1 &\n"
                     % os.environ.get("LINK_ARGS", ""))
    with open(os.path.join(stage, "radeon_hd"), "w", newline="\n") as handle:
        handle.write(os.environ.get("LINK_RADEON", RADEON))
    settings = "myfs/home/users/user/config/settings"
    commands = [
        "mkdir " + settings, "mkdir %s/boot" % settings,
        "mkdir myfs/system/settings/kernel",
        "mkdir myfs/system/settings/kernel/drivers",
        "rm myfs/system/settings/kernel/drivers/radeon_hd",
        "cp :%s/radeon_hd myfs/system/settings/kernel/drivers/radeon_hd"
        % stage,
        "rm %s/boot/UserBootscript" % settings,
        "cp :%s/UserBootscript %s/boot/UserBootscript" % (stage, settings),
        "rm myfs/home/users/user/stabtest",
        "cp :%s/stabtest myfs/home/users/user/stabtest" % stage,
        "mkdir myfs/home/users/user/stabtests",
        "rm myfs/home/users/user/stabtests/window_stress",
        "cp :%s/window_stress myfs/home/users/user/stabtests/window_stress" % tests,
        "chmod 755 myfs/home/users/user/stabtests/window_stress"]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(stab.bfs, image, stage)
    text = stab.bfs(image, commands)
    if "Unmounting FS failed" in text or "window_stress" not in stab.bfs(
            image, ["ls myfs/home/users/user/stabtests"]):
        print(text)
        print("FAIL bfs_shell did not plant the files")
        return 1
    print("planted")

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-link",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "4096",
        "-smp", "4", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-object", "rng-random,id=rng0,filename=/dev/urandom",
        "-device", "virtio-rng-pci,rng=rng0",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial, "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL,
        stderr=open(os.path.join(out, "qemu.err"), "w"))
    try:
        qmp = stab.Qmp(qmp_path)
        boot = time.time()
        started = False
        clicks = [(120, 912, 584), (135, 640, 474), (180, 912, 584),
                  (195, 640, 474)]
        seen = 0
        deadline = time.time() + 1800
        while time.time() < deadline and qemu.poll() is None:
            time.sleep(0.5)
            if not started:
                if clicks and time.time() - boot >= clicks[0][0]:
                    _, x, y = clicks.pop(0)
                    qmp.click(x, y)
                    print("click", x, y)
                if time.time() - boot > 400:
                    qmp.shot(os.path.join(out, "no-session.ppm"))
                    print("FAIL no session after 400 s")
                    return 1
            try:
                with open(serial, errors="replace") as handle:
                    lines = [line.strip() for line in handle
                             if "stab:" in line or "PANIC" in line
                             or "KERN: debugger" in line]
            except OSError:
                lines = []
            for line in lines[seen:]:
                seen += 1
                if " syslog " not in line:
                    print(line)
                words = line[line.index("stab:"):].split() \
                    if "stab:" in line else []
                if words[1:2] == ["start"]:
                    started = True
                elif words[1:2] == ["shot"]:
                    qmp.shot(os.path.join(out, words[2] + ".ppm"))
                elif words[1:2] == ["click"]:
                    qmp.click(int(words[2]), int(words[3]))
                elif words[1:2] == ["wheel"]:
                    wheel(qmp, int(words[2]), int(words[3]), int(words[4]),
                          int(words[5]))
                elif words[1:2] == ["type"]:
                    type_keys(qmp, int(words[2]))
                elif words[1:2] == ["resize"]:
                    resize(qmp, int(words[2]), int(words[3]), int(words[4]))
                elif words[1:2] == ["done"]:
                    deadline = time.time() + 5
        print("boot to end %.0f s" % (time.time() - boot))
        return 0
    finally:
        qemu.terminate()
        try:
            qemu.wait(timeout=15)
        except subprocess.TimeoutExpired:
            qemu.kill()


if __name__ == "__main__":
    sys.exit(main())
