#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The website and release screenshots, made in QEMU (docs/SCREENSHOTS.md).

Run in WSL, by the lead, on a finished build:

  scripts/qemu-screenshots.py IMAGE OUT [GROUPS]

IMAGE is the raw r5-os.image of the build (copy it right after the build;
the shared one is overwritten by the next build). GROUPS is a comma list of
desktop, graphics, settings, programs (default: all). It:

  1. copies IMAGE to OUT/shots.image and plants, with bfs_shell, the shot
     list scripts/screenshots-guest.sh as /boot/home/users/user/shots-run, the demo
     files (made here: a letter and a review document for Writan, a PDF, a
     text file) in /boot/home/users/user/shots-demo, a UserBootscript that starts the
     list after Sign in, and the Try R5 marker (scripts/r5_try_image.py);
  2. boots QEMU (KVM, std VGA, usb-tablet, usernet with IPv4 for Aomi and
     vkQuake2, serial to OUT/serial.log, QMP), takes the welcome screen,
     presses Enter for Try R5, and follows the guest's "shots:" lines;
  3. writes every screendump as OUT/png/NAME.png, lossless and at its own
     size. QEMU's screendump is the frame buffer itself: no window scaling,
     no compression, so the picture is as sharp as the screen. A shot that
     is not 1920 x 1080 is still written, and listed as wrong at the end;
  4. stops its own QEMU, copies the guest's notes and the syslog to OUT,
     and deletes OUT/shots.image.

The PNGs go into screenshots/ of r5-operating-system.github.io as they are.
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import time
import zipfile

import r5_try_image

sys.stdout.reconfigure(line_buffering=True)

HAIKU = "/home/nickr/r5os/haiku"
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "screenshots-guest.sh")
WIDTH, HEIGHT = 1920, 1080
TAG = "shots:"


def bfs(image, commands):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, image], input=text, capture_output=True,
                         text=True, timeout=300)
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

    def keys(self, names):
        self.call("send-key", keys=[{"type": "qcode", "data": name}
                                    for name in names])

    def click(self, x, y):
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x",
                                     "value": int(x * 32767 / self.width)}},
            {"type": "abs", "data": {"axis": "y",
                                     "value": int(y * 32767 / self.height)}}])
        time.sleep(0.4)
        for down in (True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"button": "left", "down": down}}])
            time.sleep(0.1)

    def dump(self, png):
        """A screendump as a lossless PNG; returns its size."""
        ppm = png[:-4] + ".ppm"
        self.call("screendump", filename=ppm)
        time.sleep(0.5)
        from PIL import Image
        with Image.open(ppm) as picture:
            picture.load()
            size = picture.size
            picture.save(png, optimize=True)
        os.remove(ppm)
        self.width, self.height = size
        return size


# --- the demo files -----------------------------------------------------
# Made here, so every run shows the same files and nothing personal. All
# text is written for these screenshots (MIT, like this script).

ODT_MANIFEST = """<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2">
 <manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.text"/>
 <manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
</manifest:manifest>
"""

ODT_HEAD = """<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:dc="http://purl.org/dc/elements/1.1/" office:version="1.2">
<office:body><office:text>
"""
ODT_TAIL = "</office:text></office:body></office:document-content>\n"


def odt(path, body):
    with zipfile.ZipFile(path, "w") as archive:
        # the mimetype first and stored, as OpenDocument asks
        archive.writestr(zipfile.ZipInfo("mimetype"),
                         "application/vnd.oasis.opendocument.text",
                         compress_type=zipfile.ZIP_STORED)
        archive.writestr("META-INF/manifest.xml", ODT_MANIFEST,
                         compress_type=zipfile.ZIP_DEFLATED)
        archive.writestr("content.xml", ODT_HEAD + body + ODT_TAIL,
                         compress_type=zipfile.ZIP_DEFLATED)


LETTER = """<text:h text:outline-level="1">Spring market</text:h>
<text:p>Dear neighbours,</text:p>
<text:p>The spring market is back on Saturday 14 March, on the square behind the library, from ten in the morning until four. This year we have room for forty stalls, a bigger corner for children, and coffee from the bakery on the corner.</text:p>
<text:h text:outline-level="2">What to bring</text:h>
<text:list>
<text:list-item><text:p>Your own table, or borrow one from us</text:p></text:list-item>
<text:list-item><text:p>Change for the first customers</text:p></text:list-item>
<text:list-item><text:p>A bag for your rubbish</text:p></text:list-item>
</text:list>
<text:h text:outline-level="2">Stalls so far</text:h>
<table:table table:name="Stalls">
<table:table-column table:number-columns-repeated="3"/>
<table:table-row><table:table-cell><text:p>Stall</text:p></table:table-cell><table:table-cell><text:p>What</text:p></table:table-cell><table:table-cell><text:p>Where</text:p></table:table-cell></table:table-row>
<table:table-row><table:table-cell><text:p>1</text:p></table:table-cell><table:table-cell><text:p>Books and comics</text:p></table:table-cell><table:table-cell><text:p>By the fountain</text:p></table:table-cell></table:table-row>
<table:table-row><table:table-cell><text:p>2</text:p></table:table-cell><table:table-cell><text:p>Plants and seeds</text:p></table:table-cell><table:table-cell><text:p>Under the trees</text:p></table:table-cell></table:table-row>
<table:table-row><table:table-cell><text:p>3</text:p></table:table-cell><table:table-cell><text:p>Bikes, repaired while you wait</text:p></table:table-cell><table:table-cell><text:p>Next to the library</text:p></table:table-cell></table:table-row>
</table:table>
<text:p>See you there!</text:p>
<text:p>Alex</text:p>
"""

REVIEW = """<text:tracked-changes>
<text:changed-region text:id="c1"><text:insertion><office:change-info><dc:creator>Sam</dc:creator><dc:date>2026-12-09T10:12:00</dc:date></office:change-info></text:insertion></text:changed-region>
<text:changed-region text:id="c2"><text:deletion><office:change-info><dc:creator>Sam</dc:creator><dc:date>2026-12-09T10:14:00</dc:date></office:change-info><text:p>almost </text:p></text:deletion></text:changed-region>
</text:tracked-changes>
<text:h text:outline-level="1">Club newsletter, March</text:h>
<text:p>The new season starts on the first Sunday of April. Training is <text:change text:change-id="c2"/>every Wednesday evening, and <text:change-start text:change-id="c1"/>from May <text:change-end text:change-id="c1"/>also on Saturday morning.</text:p>
<text:p><office:annotation><dc:creator>Sam</dc:creator><dc:date>2026-12-09T10:20:00</dc:date><text:p>Can we add the new address of the clubhouse here?</text:p></office:annotation>Members who have not paid this year's fee yet can do so at the bar, or by bank transfer before the end of the month.</text:p>
<text:p>Thank you to everyone who helped paint the clubhouse. It looks better than ever.</text:p>
"""


def pdf(path, lines):
    """A one-page PDF with a title and some text, written by hand."""
    stream = ["BT", "/F1 28 Tf", "72 760 Td", "(%s) Tj" % lines[0],
              "/F1 13 Tf", "0 -40 Td", "16 TL"]
    for line in lines[1:]:
        stream.append("(%s) '" % line.replace("(", "\\(").replace(")", "\\)"))
    stream.append("ET")
    content = "\n".join(stream).encode("latin-1")
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] "
        b"/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
        b"<< /Length %d >>\nstream\n" % len(content) + content
        + b"\nendstream",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    ]
    out = bytearray(b"%PDF-1.4\n")
    offsets = []
    for number, body in enumerate(objects, 1):
        offsets.append(len(out))
        out += b"%d 0 obj\n" % number + body + b"\nendobj\n"
    xref = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1)
    for offset in offsets:
        out += b"%010d 00000 n \n" % offset
    out += (b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n"
            % (len(objects) + 1, xref))
    with open(path, "wb") as handle:
        handle.write(out)


def make_demo(folder):
    documents = os.path.join(folder, "Documents")
    os.makedirs(documents, exist_ok=True)
    odt(os.path.join(documents, "Letter.odt"), LETTER)
    odt(os.path.join(documents, "Newsletter.odt"), REVIEW)
    pdf(os.path.join(documents, "Market.pdf"), [
        "Spring market",
        "Saturday 14 March, 10:00 to 16:00",
        "",
        "Stalls 1 to 12: the square behind the library",
        "Stalls 13 to 30: along the canal",
        "Children's corner: under the trees",
        "Coffee and cake: the bakery on the corner",
    ])
    with open(os.path.join(documents, "Groceries.txt"), "w",
              newline="\n") as handle:
        handle.write("Bread\nApples\nCoffee\nTape for the posters\n"
                     "Batteries for the bike light\n")


# --- the run ------------------------------------------------------------

def main():
    args = sys.argv[1:]
    if len(args) not in (2, 3):
        print(__doc__)
        return 2
    source, out = args[0], args[1]
    groups = args[2] if len(args) == 3 else ""
    os.makedirs(out, exist_ok=True)
    png_dir = os.path.join(out, "png")
    os.makedirs(png_dir, exist_ok=True)
    image = os.path.join(out, "shots.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)

    print("copying", source)
    shutil.copyfile(source, image)
    stage = os.path.join(out, "stage")
    if os.path.exists(stage):
        shutil.rmtree(stage)
    os.makedirs(stage)
    make_demo(os.path.join(stage, "shots-demo"))
    with open(GUEST, newline="") as f:
        guest = f.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "shots-run"), "w", newline="\n") as f:
        f.write(guest)
    with open(os.path.join(stage, "UserBootscript"), "w", newline="\n") as f:
        f.write("#!/bin/sh\nmkdir /tmp/shots.lock 2>/dev/null || exit 0\n"
                "/bin/sh /boot/home/users/user/shots-run %s > /boot/home/users/user/shots-run.txt"
                " 2>&1 &\n" % groups)

    # power_daemon turns the screen off after 10 minutes without input,
    # and the list takes longer: "never" (docs/POWER.md).
    with open(os.path.join(stage, "power"), "w", newline="\n") as f:
        f.write("display_off_on_ac 0\ndisplay_off_on_battery 0\n")

    boot = "myfs/home/users/user/config/settings/boot"
    commands = ["mkdir " + boot, "rm " + boot + "/UserBootscript",
                "cp :%s/UserBootscript %s/UserBootscript" % (stage, boot),
                "rm myfs/home/users/user/shots-run",
                "cp :%s/shots-run myfs/home/users/user/shots-run" % stage,
                "mkdir myfs/home/users/user/shots-demo",
                "mkdir myfs/home/users/user/shots-demo/Documents",
                "rm myfs/system/settings/power",
                "cp :%s/power myfs/system/settings/power" % stage]
    for name in sorted(os.listdir(os.path.join(stage, "shots-demo",
                                               "Documents"))):
        commands.append("cp :%s/shots-demo/Documents/%s "
                        "\"myfs/home/users/user/shots-demo/Documents/%s\""
                        % (stage, name, name))
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write the image")
        return 1
    if "shots-run" not in bfs(image, ["cat " + boot + "/UserBootscript"]):
        print("FAIL the UserBootscript is not in the image")
        return 1
    print("planted")

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-screenshots",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "4096",
        "-smp", "4", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        # The screen's preferred mode (EDID) is 1920 x 1080: R5 starts in
        # it, as on a real screen. Try R5 may not change the mode itself.
        "-vga", "none", "-device",
        "VGA,vgamem_mb=64,edid=on,xres=%d,yres=%d" % (WIDTH, HEIGHT),
        "-usb", "-device", "usb-tablet",
        # ipv4=on: with only ipv6=on QEMU turns IPv4 off
        "-netdev", "user,id=net0,ipv4=on,ipv6=on",
        "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    result = 1
    sizes = {}
    missing = []
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        # The welcome screen of the install medium (Try R5 or Install R5).
        time.sleep(60)
        sizes["welcome-light"] = qmp.dump(
            os.path.join(png_dir, "welcome-light.png"))
        seen = 0
        started = False
        next_enter = time.time()
        next_nudge = 0
        deadline = time.time() + 600
        while time.time() < deadline:
            time.sleep(0.3)
            try:
                with open(serial, errors="replace") as f:
                    lines = [l.strip() for l in f if TAG in l]
            except OSError:
                lines = []
            if not started and time.time() >= next_enter:
                qmp.keys(["ret"])
                next_enter = time.time() + 15
            # The screen saver starts after 10 minutes without input and
            # covers the screen; the list takes longer. Shift alone does
            # nothing in the scenes and counts as input.
            if started and time.time() >= next_nudge:
                qmp.keys(["shift"])
                next_nudge = time.time() + 120
            for line in lines[seen:]:
                seen += 1
                words = line[line.index(TAG) + len(TAG):].split()
                if not words:
                    continue
                print(" ".join(words))
                kind = words[0]
                if kind == "start":
                    started = True
                    deadline = time.time() + 5400
                elif kind == "shot" and len(words) >= 2:
                    name = words[1]
                    sizes[name] = qmp.dump(
                        os.path.join(png_dir, name + ".png"))
                elif kind == "key" and len(words) >= 2:
                    qmp.keys([words[1]])
                elif kind == "keys" and len(words) >= 2:
                    qmp.keys(words[1:])
                elif kind == "click" and len(words) >= 3:
                    qmp.click(float(words[1]), float(words[2]))
                elif kind == "missing":
                    missing.append(" ".join(words[1:]))
                elif kind == "done":
                    result = 0
                    deadline = 0
                    break
        if result != 0:
            print("FAIL the guest did not finish")
            qmp.dump(os.path.join(out, "last.png"))
        qmp.call("system_powerdown")
        time.sleep(20)
        qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()

    bfs(image, ["cp myfs/home/users/user/shots-notes.txt :%s/notes.txt" % out,
                "cp myfs/home/users/user/shots-run.txt :%s/shots-run.txt" % out,
                "cp myfs/system/var/log/syslog :%s/syslog.txt" % out])
    os.remove(image)
    shutil.rmtree(stage, ignore_errors=True)

    wrong = {name: size for name, size in sizes.items()
             if size != (WIDTH, HEIGHT)}
    print("%d shots in %s" % (len(sizes), png_dir))
    for name, size in sorted(wrong.items()):
        print("WRONG SIZE %s: %dx%d" % (name, size[0], size[1]))
    for what in missing:
        print("MISSING", what)
    if wrong and result == 0:
        result = 3
    return result


if __name__ == "__main__":
    raise SystemExit(main())
