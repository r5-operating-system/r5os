#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The website and release screenshots, made in QEMU (docs/SCREENSHOTS.md).

Run in WSL, by the lead, on a finished build:

  scripts/qemu-screenshots.py IMAGE OUT [GROUPS]

IMAGE is the raw r5-os.image of the build (copy it right after the build;
the shared one is overwritten by the next build). GROUPS is a comma list of
welcome, installer, recovery, desktop, graphics, settings, programs (default:
all). It boots up to three times:

  1. installer: OUT/shots-installer.image with an empty 24 GB second disk
     (OUT/install-target.img, sparse). A launch job runs the shot list as
     root before Sign in; it chooses Install R5 on the welcome screen and
     installs onto the second disk, taking the disk, account, progress and
     done steps. The installer's own restart ends this boot (-no-reboot).
     The run's own disk is the installation medium, which the installer
     does not show;
  2. recovery: the disk the installer made, through UEFI (OVMF, q35, a USB
     keyboard: the loader only gets keys from one). Esc opens the loader's
     menu, Advanced options, recovery; the recovery screen is taken after
     RECOVERY_WAIT seconds. Needs the installer group in the same run;
     SHOTS_OVMF names the OVMF code file if it is not in /usr/share/OVMF;
  3. session: OUT/shots.image. The launch job takes the welcome screen and
     Sign in, then signs in (Try R5); the UserBootscript runs the desktop
     scenes as the person.

For the installer and session boots it plants, with bfs_shell, the shot list scripts/screenshots-guest.sh
as /boot/home/users/user/shots-run, the launch job, the demo files (made
here: a letter and a review document for Writan, a PDF, a text file) in
/boot/home/users/user/shots-demo, the UserBootscript, and the Try R5 marker
(scripts/r5_try_image.py). QEMU: KVM, std VGA, usb-tablet, usernet with IPv4
for Aomi, serial to OUT/serial-MODE.log, QMP. The
script follows the guest's "shots:" lines, and writes every screendump as
OUT/png/NAME.png, lossless and at its own size. QEMU's screendump is the
frame buffer itself: no window scaling, no compression, so the picture is
as sharp as the screen. A shot that is not 1920 x 1080 is still written,
and listed as wrong at the end.

Before each shot the guest checks the visible windows against the windows
the scene expects. OUT/shots.txt lists every shot with those windows and a
warning for each extra or missing one; the same warnings are printed at
the end. At the end the script copies the guest's notes and the syslogs to
OUT and deletes its image copies and the second disk.

The PNGs go into screenshots/ of r5-operating-system.github.io as they are.
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import hashlib
import struct
import time
import urllib.request
import zipfile

import r5_try_image

sys.stdout.reconfigure(line_buffering=True)

HAIKU = "/home/nickr/r5os/haiku"
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "screenshots-guest.sh")
WALLPAPERS = os.path.join(ROOT, "docs", "website", "brand-kit", "wallpapers")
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
    # The photo archive holds R5's own wallpapers from the brand kit, so the
    # archive scene has a few pictures to show, and nothing personal.
    pictures = os.path.join(folder, "Pictures")
    os.makedirs(pictures, exist_ok=True)
    for name in sorted(os.listdir(WALLPAPERS)):
        if name.endswith((".png", ".jpg")):
            shutil.copyfile(os.path.join(WALLPAPERS, name),
                            os.path.join(pictures, name))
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

GROUPS = ("welcome", "installer", "recovery", "desktop", "graphics",
          "settings", "programs")
SESSION_GROUPS = ("welcome", "desktop", "graphics", "settings", "programs")
# The installer's target: an empty disk, never the run's own. Erasing it
# makes the EFI partition, R5's partition (at least 4 GB) and the recovery
# partition of 14 GB (DiskList.cpp, install_erased_disk_fits()). The file is
# sparse: it takes only the room the installer writes, and it is deleted at
# the end.
TARGET_SIZE = 24 * 1024 ** 3
HOME = "myfs/home/users/user"
GUEST_HOME = "/boot/home/users/user"

# Recovery starts from the boot menu of an installed disk, which only UEFI
# starts (the installer writes EFI/BOOT/BOOTX64.EFI on the target's EFI
# partition, WorkerThread::_WriteFallbackLoader()). OVMF from WSL's ovmf
# package, or SHOTS_OVMF (the code file; the variables file beside it).
OVMF_CODE = os.environ.get("SHOTS_OVMF", "/usr/share/OVMF/OVMF_CODE_4M.fd")
# The loader opens its menu on Space or Esc, read three times 100 ms apart
# right after it starts (console_check_boot_keys(), efi/console.cpp). Esc,
# not Space: Space in the open menu starts the chosen item, and a Space
# pressed while the loader mounts its volumes waits in the firmware's key
# buffer. Esc is pressed only after OVMF hands over ("BdsDxe: starting"),
# because OVMF itself opens its setup on Esc. The keys only arrive from a
# USB keyboard in QEMU (owner, 10 Dec 2026).
LOADER_STARTED = "BdsDxe: starting"
LOADER_WELCOME = "Welcome to the Haiku boot loader"
# The menu (user_menu(), loader/menu.cpp): "R5 Operating System", then
# "Advanced options..." (no other system on this disk); under it "Use a
# previous state...", then "R5 Operating System, recovery...".
RECOVERY_KEYS = [["down"], ["ret"], ["down"], ["ret"]]
# Recovery runs read-only from its partition and has no shot list of its
# own: the screen is taken after this long.
RECOVERY_WAIT = 180

# QEMU key names (qcodes) for "type": the letters, digits and a few signs
# the guest types (a name, a password).
SIGNS = {" ": ["spc"], "-": ["minus"], "_": ["shift", "minus"],
         ".": ["dot"], "/": ["slash"]}


def type_text(qmp, text):
    for ch in text:
        if ch.isascii() and ch.isalpha():
            names = ["shift", ch.lower()] if ch.isupper() else [ch]
        elif ch.isascii() and ch.isdigit():
            names = [ch]
        elif ch in SIGNS:
            names = SIGNS[ch]
        else:
            print("cannot type", repr(ch))
            continue
        qmp.keys(names)
        time.sleep(0.08)


# The official, unmodified Quake II demo, as vkQuake II's own first start
# downloads it (distro/vkquake2/r5_first_start.cpp: kDemoUrlPrimary,
# kDemoUrlFallback, kDemoExpectedSha256, kDemoExpectedBytes). It is fetched
# here, checked, cached in OUT, and planted only into the screenshot copy of
# the image; it is never committed and never in the real image.
Q2_DEMO_URLS = (
    "https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake2/"
    "q2-314-demo-x86.exe",
    "http://deponie.yamagi.org/quake2/idstuff/q2-314-demo-x86.exe")
Q2_DEMO_SHA256 = ("7ace5a43983f10d6bdc9d9b6e17a1032"
                  "ba6223118d389bd170df89b945a04a1e")
Q2_DEMO_BYTES = 39015499
Q2_PAK = "Install/Data/baseq2/pak0.pak"


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def pak_maps(path):
    """The maps in a Quake II pak (header "PACK", directory offset and
    length, 64-byte entries of a 56-byte name, offset and length)."""
    with open(path, "rb") as f:
        magic, offset, length = struct.unpack("<4sii", f.read(12))
        if magic != b"PACK":
            return []
        f.seek(offset)
        table = f.read(length)
    maps = []
    for i in range(0, len(table) - 63, 64):
        name = table[i:i + 56].split(b"\0", 1)[0].decode("latin-1")
        if name.startswith("maps/") and name.endswith(".bsp"):
            maps.append(name[5:-4])
    return maps


def fetch_q2_demo(out):
    """OUT/q2-demo/pak0.pak from the checked demo archive, and the map to
    open: demo1 when the pak has it, else its first map. (None, None) when
    the download or the check fails; the reason is printed."""
    cache = os.path.join(out, "q2-demo")
    os.makedirs(cache, exist_ok=True)
    archive = os.path.join(cache, "q2-314-demo-x86.exe")
    pak = os.path.join(cache, "pak0.pak")
    if not (os.path.exists(archive)
            and os.path.getsize(archive) == Q2_DEMO_BYTES
            and sha256_of(archive) == Q2_DEMO_SHA256):
        if os.path.exists(pak):
            os.remove(pak)
        for url in Q2_DEMO_URLS:
            print("vkquake2: downloading", url)
            try:
                with urllib.request.urlopen(url, timeout=60) as reply, \
                        open(archive, "wb") as f:
                    shutil.copyfileobj(reply, f)
            except OSError as error:
                print("vkquake2: download failed:", error)
                continue
            if (os.path.getsize(archive) == Q2_DEMO_BYTES
                    and sha256_of(archive) == Q2_DEMO_SHA256):
                break
            print("vkquake2: wrong size or SHA-256 from", url)
        else:
            if os.path.exists(archive):
                os.remove(archive)
            return None, None
    if not os.path.exists(pak):
        # A ZIP self-extractor; only baseq2/pak0.pak is taken, no program.
        try:
            with zipfile.ZipFile(archive) as z, z.open(Q2_PAK) as src, \
                    open(pak, "wb") as dst:
                shutil.copyfileobj(src, dst)
        except (OSError, KeyError, zipfile.BadZipFile) as error:
            print("vkquake2: no", Q2_PAK, "in the demo:", error)
            if os.path.exists(pak):
                os.remove(pak)
            return None, None
    maps = pak_maps(pak)
    if not maps:
        print("vkquake2: no maps in", pak)
        return None, None
    return pak, "demo1" if "demo1" in maps else maps[0]


def plant(source, image, stage, mode, groups):
    """Copies SOURCE to IMAGE and plants the shot list, the demo files, the
    launch job that starts it as root before Sign in (MODE "installer" or
    "session"), the UserBootscript (session only), "never" for the screen,
    and the Try R5 marker. Returns False when bfs_shell did not write."""
    print("copying", source, "to", image)
    shutil.copyfile(source, image)
    if os.path.exists(stage):
        shutil.rmtree(stage)
    os.makedirs(stage)
    make_demo(os.path.join(stage, "shots-demo"))
    with open(GUEST, newline="") as f:
        guest = f.read().replace("\r\n", "\n")
    files = {"shots-run": guest}
    files["UserBootscript"] = (
        "#!/bin/sh\nmkdir /tmp/shots.lock 2>/dev/null || exit 0\n"
        "/bin/sh %s/shots-run %s > %s/shots-run.txt 2>&1 &\n"
        % (GUEST_HOME, groups, GUEST_HOME))
    # Before Sign in, as root: the welcome screen, Sign in and the
    # installer run on Login's own desktop (uid 0), which only a uid 0
    # program can change (r5-effects-test theme mode).
    files["root-job"] = (
        "job x-vnd.R5OS-screenshots {\n"
        "\tlaunch /bin/sh %s/shots-run --root %s %s\n"
        "\ton initial_volumes_mounted\n"
        "}\n" % (GUEST_HOME, mode, groups)).replace(" \n", "\n")
    # power_daemon turns the screen off after 10 minutes without input,
    # and the list takes longer: "never" (docs/POWER.md).
    files["power"] = "display_off_on_ac 0\ndisplay_off_on_battery 0\n"
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as f:
            f.write(text)

    boot = HOME + "/config/settings/boot"
    commands = ["mkdir " + boot, "mkdir myfs/system/settings/launch",
                "rm " + HOME + "/shots-run",
                "cp :%s/shots-run %s/shots-run" % (stage, HOME),
                "rm myfs/system/settings/launch/screenshots",
                "cp :%s/root-job myfs/system/settings/launch/screenshots"
                % stage,
                "rm myfs/system/settings/power",
                "cp :%s/power myfs/system/settings/power" % stage]
    if mode == "session":
        commands += ["rm " + boot + "/UserBootscript",
                     "cp :%s/UserBootscript %s/UserBootscript"
                     % (stage, boot),
                     "mkdir " + HOME + "/shots-demo",
                     "mkdir " + HOME + "/shots-demo/Documents",
                     "mkdir " + HOME + "/shots-demo/Pictures"]
        # The game's data for the vkquake2 scene, in shots-demo/q2; the
        # guest copies it where the first start puts it, as the person.
        if "graphics" in (groups.split(",") if groups else GROUPS):
            pak, level = fetch_q2_demo(os.path.dirname(stage))
            if pak:
                with open(os.path.join(stage, "q2-map"), "w",
                          newline="\n") as f:
                    f.write(level + "\n")
                commands += ["mkdir " + HOME + "/shots-demo/q2",
                             "cp :%s %s/shots-demo/q2/pak0.pak" % (pak, HOME),
                             "cp :%s/q2-map %s/shots-demo/q2/map"
                             % (stage, HOME)]
                print("vkquake2: demo planted, map", level)
            else:
                print("WARNING vkquake2: no demo; the scene is skipped")
        for folder in ("Documents", "Pictures"):
            for name in sorted(os.listdir(os.path.join(stage, "shots-demo",
                                                       folder))):
                commands.append("cp :%s/shots-demo/%s/%s "
                                "\"%s/shots-demo/%s/%s\""
                                % (stage, folder, name, HOME, folder, name))
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write", image)
        return False
    job = bfs(image, ["cat myfs/system/settings/launch/screenshots"])
    if "shots-run --root " + mode not in job:
        print("FAIL the launch job is not in", image)
        return False
    if mode == "session" and "shots-run" not in bfs(
            image, ["cat " + boot + "/UserBootscript"]):
        print("FAIL the UserBootscript is not in", image)
        return False
    return True


class Report:
    """What the guests said: sizes of the shots, the windows each shot
    should show, and what did not fit."""

    def __init__(self):
        self.order = []
        self.sizes = {}
        self.expects = {}
        self.extras = {}
        self.absents = {}
        self.tidied = []
        self.missing = []

    def shot(self, name, size):
        if name not in self.sizes:
            self.order.append(name)
        self.sizes[name] = size


def run_boot(image, out, png_dir, report, mode, extra_drives=()):
    """Boots IMAGE and follows the guest's "shots:" lines until it says
    done, or QEMU stops (the installer's own restart ends its boot).
    Returns True when the guest finished."""
    serial = os.path.join(out, "serial-%s.log" % mode)
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)
    drives = ["-drive", "file=%s,format=raw,if=ide,index=0,media=disk"
              % image]
    for index, drive in enumerate(extra_drives, 1):
        drives += ["-drive", "file=%s,format=raw,if=ide,index=%d,media=disk"
                   % (drive, index)]
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-screenshots-" + mode,
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "4096",
        "-smp", "4", "-display", "none"] + drives + [
        # The screen's preferred mode (EDID) is 1920 x 1080: R5 starts in
        # it, as on a real screen. Try R5 may not change the mode itself.
        "-vga", "none", "-device",
        "VGA,vgamem_mb=64,edid=on,xres=%d,yres=%d" % (WIDTH, HEIGHT),
        "-usb", "-device", "usb-tablet",
        # ipv4=on: with only ipv6=on QEMU turns IPv4 off
        "-netdev", "user,id=net0,ipv4=on,ipv6=on",
        "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path]
        # The installer restarts ten seconds after Done: QEMU stops then,
        # instead of starting the medium again.
        + (["-no-reboot"] if mode == "installer" else []),
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    finished = False
    installed = False
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        seen = 0
        root = False
        started = False
        boot_time = time.time()
        next_enter = 0
        next_nudge = 0
        deadline = time.time() + (5400 if mode == "installer" else 900)
        while time.time() < deadline and qemu.poll() is None:
            time.sleep(0.3)
            try:
                with open(serial, errors="replace") as f:
                    lines = [l.strip() for l in f if TAG in l]
            except OSError:
                lines = []
            # Without the root job (an image that does not start it) the
            # session still runs: Enter on the welcome screen chooses
            # Try R5, and on Sign in signs in.
            if (mode == "session" and not root and not started
                    and time.time() - boot_time > 300
                    and time.time() >= next_enter):
                if next_enter == 0:
                    print("WARNING no root job after 300 s; Enter for "
                          "Try R5 and Sign in")
                    report.missing.append("root job (no welcome or "
                                          "Sign in shots)")
                qmp.keys(["ret"])
                next_enter = time.time() + 15
            # The screen saver starts after 10 minutes without input and
            # covers the screen; the list takes longer. Shift alone does
            # nothing in the scenes and counts as input.
            if (root or started) and time.time() >= next_nudge:
                qmp.keys(["shift"])
                next_nudge = time.time() + 120
            for line in lines[seen:]:
                seen += 1
                text = line[line.index(TAG) + len(TAG):].strip()
                words = text.split()
                if not words:
                    continue
                print(mode + ": " + text)
                kind = words[0]
                rest = text[len(kind):].strip()
                if kind == "root":
                    root = True
                elif kind == "start":
                    started = True
                    deadline = time.time() + 5400
                elif kind == "installed":
                    installed = True
                elif kind == "shot" and len(words) >= 2:
                    name = words[1]
                    report.shot(name, qmp.dump(
                        os.path.join(png_dir, name + ".png")))
                elif kind == "key" and len(words) >= 2:
                    qmp.keys([words[1]])
                elif kind == "keys" and len(words) >= 2:
                    qmp.keys(words[1:])
                elif kind == "type" and rest:
                    type_text(qmp, rest)
                elif kind == "click" and len(words) >= 3:
                    qmp.click(float(words[1]), float(words[2]))
                elif kind == "expect" and len(words) >= 2:
                    report.expects[words[1]] = [
                        e for e in " ".join(words[2:]).split(";") if e]
                elif kind == "extra" and len(words) >= 3:
                    report.extras.setdefault(words[1], []).append(
                        " ".join(words[2:]))
                elif kind == "absent" and len(words) >= 3:
                    report.absents.setdefault(words[1], []).append(
                        " ".join(words[2:]))
                elif kind == "tidy":
                    report.tidied.append(rest)
                elif kind == "missing":
                    report.missing.append(rest)
                elif kind == "done":
                    finished = True
                    deadline = 0
                    break
        if mode == "installer" and installed and qemu.poll() is not None:
            # The installer restarted the computer after Done.
            finished = True
        if not finished:
            print("FAIL the %s boot did not finish" % mode)
            if qemu.poll() is None:
                qmp.dump(os.path.join(out, "last-%s.png" % mode))
        if qemu.poll() is None:
            qmp.call("system_powerdown")
            time.sleep(20)
            if qemu.poll() is None:
                qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()
    if os.path.exists(qmp_path):
        os.remove(qmp_path)
    return finished


def run_recovery(target, out, png_dir, report):
    """Starts the disk the installer made, through UEFI with a USB
    keyboard, opens the loader's menu and chooses recovery, then takes the
    recovery screen (light only, as the installer). True when the shot was
    taken."""
    template = os.path.join(os.path.dirname(OVMF_CODE), "OVMF_VARS_4M.fd")
    if not (os.path.exists(OVMF_CODE) and os.path.exists(template)):
        print("FAIL no OVMF (%s); set SHOTS_OVMF" % OVMF_CODE)
        report.missing.append("recovery: no OVMF in WSL")
        return False
    vars_copy = os.path.join(out, "recovery-vars.fd")
    shutil.copyfile(template, vars_copy)
    serial = os.path.join(out, "serial-recovery.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-screenshots-recovery",
        "-machine", "q35,accel=kvm", "-cpu", "host", "-m", "4096",
        "-smp", "4", "-display", "none",
        "-drive", "if=pflash,format=raw,readonly=on,file=" + OVMF_CODE,
        "-drive", "if=pflash,format=raw,file=" + vars_copy,
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % target,
        "-vga", "none", "-device",
        "VGA,vgamem_mb=64,edid=on,xres=%d,yres=%d" % (WIDTH, HEIGHT),
        "-usb", "-device", "usb-tablet", "-device", "usb-kbd",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path, "-no-reboot"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def serial_has(text):
        try:
            with open(serial, errors="replace") as f:
                return text in f.read()
        except OSError:
            return False

    taken = False
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        start = time.time()
        while (not serial_has(LOADER_STARTED) and time.time() - start < 60
               and qemu.poll() is None):
            time.sleep(0.1)
        if not serial_has(LOADER_STARTED):
            print("WARNING no \"%s\" on the serial port; Esc anyway"
                  % LOADER_STARTED)
        start = time.time()
        while (not serial_has(LOADER_WELCOME) and time.time() - start < 30
               and qemu.poll() is None):
            qmp.keys(["esc"])
            time.sleep(0.1)
        time.sleep(5)
        qmp.dump(os.path.join(out, "recovery-menu.png"))
        for keys in RECOVERY_KEYS:
            qmp.keys(keys)
            time.sleep(1.5)
        qmp.dump(os.path.join(out, "recovery-menu-chosen.png"))
        time.sleep(RECOVERY_WAIT)
        if qemu.poll() is None:
            report.shot("recovery-light", qmp.dump(
                os.path.join(png_dir, "recovery-light.png")))
            report.expects["recovery-light"] = ["Recovery (not checked: "
                                                "no shot list in recovery)"]
            taken = True
            print("recovery: shot recovery-light")
        if qemu.poll() is None:
            qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()
    for name in (qmp_path, vars_copy):
        if os.path.exists(name):
            os.remove(name)
    if not taken:
        print("FAIL the recovery boot stopped before its shot")
        report.missing.append("recovery screen")
    return taken


def write_list(out, report):
    """OUT/shots.txt: every shot with the windows it should show, and what
    the check found. Returns the number of warnings."""
    warnings = 0
    with open(os.path.join(out, "shots.txt"), "w", newline="\n") as f:
        for name in report.order:
            size = report.sizes[name]
            expects = report.expects.get(name)
            f.write("%s  %dx%d\n" % (name, size[0], size[1]))
            if expects is None:
                f.write("    windows: not checked\n")
            else:
                f.write("    windows: %s\n" % (", ".join(expects)
                                              or "only the desktop"))
            for what in report.extras.get(name, []):
                f.write("    WARNING extra window: %s\n" % what)
                print("WARNING %s: extra window %s" % (name, what))
                warnings += 1
            for what in report.absents.get(name, []):
                f.write("    WARNING window not there: %s\n" % what)
                print("WARNING %s: window not there: %s" % (name, what))
                warnings += 1
        for what in report.tidied:
            f.write("left over, closed: %s\n" % what)
    return warnings


def main():
    args = sys.argv[1:]
    if len(args) not in (2, 3):
        print(__doc__)
        return 2
    source, out = args[0], args[1]
    groups = args[2] if len(args) == 3 else ""
    chosen = [g for g in groups.split(",") if g] or list(GROUPS)
    unknown = [g for g in chosen if g not in GROUPS]
    if unknown:
        print("unknown group:", ", ".join(unknown))
        return 2
    os.makedirs(out, exist_ok=True)
    png_dir = os.path.join(out, "png")
    os.makedirs(png_dir, exist_ok=True)
    stage = os.path.join(out, "stage")
    report = Report()
    result = 0
    target = os.path.join(out, "install-target.img")

    # 1. The installer, on its own copy of the image and its own boot,
    # onto an empty second disk. It ends with the installer's restart.
    if "installer" in chosen:
        image = os.path.join(out, "shots-installer.image")
        if plant(source, image, stage, "installer", groups):
            with open(target, "wb") as handle:
                handle.truncate(TARGET_SIZE)
            print("planted (installer)")
            if not run_boot(image, out, png_dir, report, "installer",
                            [target]):
                result = 1
            bfs(image, ["cp myfs/system/var/shots-root-notes.txt "
                        ":%s/installer-root-notes.txt" % out,
                        "cp myfs/system/var/log/syslog "
                        ":%s/installer-syslog.txt" % out])
        else:
            result = 1
        if os.path.exists(image):
            os.remove(image)

    # 2. Recovery, from the disk the installer just made.
    if "recovery" in chosen:
        if os.path.exists(target) and report.sizes.get(
                "installer-done-light"):
            if not run_recovery(target, out, png_dir, report):
                result = 1
        else:
            print("FAIL recovery needs the installer's disk; run the "
                  "installer group too")
            report.missing.append("recovery (no installed disk)")
            result = 1
    if os.path.exists(target):
        os.remove(target)

    # 3. The welcome screen, Sign in and the desktop scenes.
    if any(g in chosen for g in SESSION_GROUPS):
        image = os.path.join(out, "shots.image")
        if plant(source, image, stage, "session", groups):
            print("planted (session)")
            if not run_boot(image, out, png_dir, report, "session"):
                result = 1
            bfs(image, ["cp %s/shots-notes.txt :%s/notes.txt" % (HOME, out),
                        "cp %s/shots-run.txt :%s/shots-run.txt" % (HOME, out),
                        "cp myfs/system/var/shots-root-notes.txt "
                        ":%s/root-notes.txt" % out,
                        "cp myfs/system/var/log/syslog :%s/syslog.txt" % out])
        else:
            result = 1
        if os.path.exists(image):
            os.remove(image)
    shutil.rmtree(stage, ignore_errors=True)

    # 4. The list of shots, with the windows each should show.
    wrong = {name: size for name, size in report.sizes.items()
             if size != (WIDTH, HEIGHT)}
    warnings = write_list(out, report)
    print("%d shots in %s, listed in %s" % (len(report.sizes), png_dir,
                                            os.path.join(out, "shots.txt")))
    for name, size in sorted(wrong.items()):
        print("WRONG SIZE %s: %dx%d" % (name, size[0], size[1]))
    for what in report.missing:
        print("MISSING", what)
    for what in report.tidied:
        print("LEFT OVER, closed:", what)
    print("%d window warnings" % warnings)
    if wrong and result == 0:
        result = 3
    return result


if __name__ == "__main__":
    raise SystemExit(main())
