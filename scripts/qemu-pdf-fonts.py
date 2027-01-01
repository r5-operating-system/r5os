#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""Save as PDF font test. One private QEMU boot of a copy of r5-os.image.

  scripts/qemu-pdf-fonts.py IMAGE OUT

Builds scripts/pdf-font-page with the Haiku cross compiler, plants it and
scripts/pdf-fonts-guest.sh, boots, and checks the PDF. Deletes nothing
outside OUT; the caller deletes the image copy.
"""

import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import r5_try_image

sys.stdout.reconfigure(line_buffering=True)

HAIKU = os.path.expanduser("~/r5os/haiku")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
CXX = HAIKU + "/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-g++"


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

    def alt_p(self):
        self.call("send-key", keys=[
            {"type": "qcode", "data": "alt"},
            {"type": "qcode", "data": "p"}])

    def click(self, x, y, width=1280, height=800):
        # usb-tablet absolute axes run from 0 to 32767.
        ax = int(x * 32767 / width)
        ay = int(y * 32767 / height)
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x", "value": ax}},
            {"type": "abs", "data": {"axis": "y", "value": ay}}])
        self.call("input-send-event", events=[
            {"type": "btn", "data": {"down": True, "button": "left"}}])
        self.call("input-send-event", events=[
            {"type": "btn", "data": {"down": False, "button": "left"}}])

    def dump(self, path):
        self.call("screendump", filename=path)
        time.sleep(0.4)


def to_png(ppm):
    try:
        from PIL import Image
        Image.open(ppm).save(ppm[:-4] + ".png")
        os.remove(ppm)
        return ppm[:-4] + ".png"
    except Exception as error:
        print("png:", error)
        return ppm


def check_pdf(path):
    data = open(path, "rb").read()
    print("pdf", path, "bytes", len(data))
    bases = re.findall(br"/BaseFont\s*/([^\s/>]+)", data)
    names = []
    for raw in bases:
        name = raw.decode("latin1", "replace")
        if name not in names:
            names.append(name)
    embedded = b"/FontFile2" in data or b"/FontFile3" in data
    print("fonts", ", ".join(names) if names else "(none)")
    print("embedded-stream", embedded)
    # WinAnsi '?' is the byte 0x3F in a text show. Real text is UTF-16
    # for an embedded font. Look for the sample letters both ways.
    samples = {
        "Latin fox": "fox",
        "Greek alpha": "\u03b1",
        "Cyrillic ya": "\u044f",
        "Arabic alif": "\u0627",
        "Hiragana a": "\u3042",
        "Kanji nichi": "\u65e5",
    }
    text = ""
    try:
        from pypdf import PdfReader
        reader = PdfReader(path)
        text = "\n".join(page.extract_text() or "" for page in reader.pages)
        print("extracted:")
        print(text)
    except Exception as error:
        print("pypdf:", error)
        text = data.decode("latin1", "replace")
    for label, sample in samples.items():
        utf16 = sample.encode("utf-16-be")
        found = sample in text or utf16 in data or sample.encode("utf-8") in data
        print("glyph", label, "yes" if found else "NO")
    marks = text.count("?")
    print("question-marks", marks)
    helvetica = any(name == "Helvetica" for name in names)
    print("helvetica", helvetica)
    return names, embedded, text


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    source, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "pdf-fonts.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)

    page = os.path.join(out, "pdf-font-page")
    subprocess.check_call([
        CXX, "-O2", "-Wall", "-o", page,
        os.path.join(ROOT, "scripts", "pdf-font-page.cpp"), "-lbe"])

    print("copying", source)
    shutil.copyfile(source, image)
    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    with open(os.path.join(ROOT, "scripts", "pdf-fonts-guest.sh"),
              newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "pdffonts"), "w", newline="\n") as handle:
        handle.write(guest)
    os.chmod(os.path.join(stage, "pdffonts"), 0o755)
    shutil.copy(page, os.path.join(stage, "pdf-font-page"))
    boot = "#!/bin/sh\n/bin/sh /boot/home/users/user/pdffonts > /boot/home/users/user/pdffonts.txt 2>&1 &\n"
    with open(os.path.join(stage, "UserBootscript"), "w", newline="\n") as handle:
        handle.write(boot)
    with open(os.path.join(stage, "radeon_hd"), "w", newline="\n") as handle:
        handle.write("gpu_compositor_lavapipe true\n")

    drivers = "myfs/system/settings/kernel/drivers"
    settings = "myfs/home/users/user/config/settings/boot"
    commands = [
        "mkdir myfs/system/settings/kernel",
        "mkdir " + drivers,
        "mkdir " + settings,
        "rm " + drivers + "/radeon_hd",
        "cp :%s/radeon_hd %s/radeon_hd" % (stage, drivers),
        "rm " + settings + "/UserBootscript",
        "cp :%s/UserBootscript %s/UserBootscript" % (stage, settings),
        "rm myfs/home/users/user/pdffonts",
        "cp :%s/pdffonts myfs/home/users/user/pdffonts" % stage,
        "rm myfs/home/users/user/pdf-font-page",
        "cp :%s/pdf-font-page myfs/home/users/user/pdf-font-page" % stage,
        "chmod 755 myfs/home/users/user/pdf-font-page",
    ]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell")
        return 1
    print("planted")

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-pdf-fonts",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048", "-smp", "2",
        "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-object", "rng-random,id=rng0,filename=/dev/urandom",
        "-device", "virtio-rng-pci,rng=rng0",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    result = 1
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        seen = 0
        next_enter = time.time() + 25
        started = False
        deadline = time.time() + 1500
        while time.time() < deadline:
            time.sleep(0.3)
            try:
                with open(serial, errors="replace") as handle:
                    lines = [line.strip() for line in handle
                             if "pdffont:" in line]
            except OSError:
                lines = []
            if not started and time.time() >= next_enter:
                qmp.key("ret")
                next_enter = time.time() + 12
            for line in lines[seen:]:
                seen += 1
                words = line[line.index("pdffont:") + 8:].split()
                print("guest", " ".join(words))
                if not words:
                    continue
                if words[0] == "start":
                    started = True
                    deadline = time.time() + 700
                elif words[0] == "shot":
                    ppm = os.path.join(out, words[1] + ".ppm")
                    qmp.dump(ppm)
                    print("shot", to_png(ppm))
                elif words[0] == "click":
                    cx = int(words[1]) if len(words) > 2 else 220
                    cy = int(words[2]) if len(words) > 2 else 180
                    qmp.click(cx, cy)
                elif words[0] == "key" and len(words) > 1:
                    if words[1] == "altp":
                        qmp.alt_p()
                    elif words[1] == "ret":
                        qmp.key("ret")
                elif words[0] == "done":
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

    listing = bfs(image, [
        "ls myfs/home/users/user",
        "ls myfs/home/users/user/Documents",
        "cp myfs/system/var/log/syslog :%s/syslog.txt" % out,
        "cp myfs/home/users/user/pdffonts.txt :%s/pdffonts.txt" % out,
        "cp myfs/home/users/user/pdf-font-page.txt :%s/pdf-font-page.txt" % out,
        "cp myfs/home/users/user/hey-print.txt :%s/hey-print.txt" % out,
    ])
    print(listing)
    # copy every pdf the listing names
    for name in re.findall(r"\d\d:\d\d:\d\d\s+([^\r\n]+\.pdf)", listing):
        name = name.strip()
        dest = os.path.join(out, name.replace(" ", "_"))
        bfs(image, ["cp \"myfs/home/users/user/Documents/%s\" :%s" % (name, dest)])
        if os.path.exists(dest):
            check_pdf(dest)
    return result


if __name__ == "__main__":
    sys.exit(main())
