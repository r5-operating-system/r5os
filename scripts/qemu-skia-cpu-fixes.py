#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""One QEMU boot for the Skia CPU fixes of 7 Dec 2026 (Lavapipe composes,
Skia raster draws the windows: what `gpu false` gives on the 5625U).

Works on a private copy of the image and never stops another QEMU. Plants
scripts/skia-cpu-fixes-guest.sh, the radeon_hd settings and a Writan test
document (text, a striped picture, more text), then:

  churn   twelve StyledEdit windows opened, resized three times and
          closed; app_server must still run, and the window memory is
          reported before and after ("window memory N MB, of which back
          buffers M MB", from the gpu_debug report)
  about   the About R5 page after its header animation (the pebble's blue)
  menu    Writan's Edit menu opened (a burst of screendumps) and the
          pointer moved between two items (a burst at each move); every
          shot must show the text of both items
  scroll  Writan scrolled down over the picture and back up, slowly and
          fast; the top must match the top before the scroll

Usage (in WSL): python3 scripts/qemu-skia-cpu-fixes.py IMAGE OUT
IMAGE is a built r5-os.image; it is not changed (the script works on its
own copy, OUT/skia.image, and removes that at the end). OUT must be on the
WSL file system (/home/...), not /mnt/c: QEMU's control socket lives there.
Needs bfs_shell in the shared tree's build tools. One QEMU of its own, about
15 minutes; it never stops another QEMU. Writes OUT/report.txt (PASS/FAIL
per check), the screendumps as PNG and OUT/serial.log. If app_server enters
the debugger, the script types save-report there and copies the report
(registers of every thread) to OUT/crash.report, and the run ends.
SKIA_RADEON in the environment replaces the radeon_hd settings
("key value;key value").
"""

import importlib.util
import io
import os
import shutil
import subprocess
import sys
import time
import zipfile

sys.stdout.reconfigure(line_buffering=True)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec = importlib.util.spec_from_file_location(
    "stability", os.path.join(ROOT, "scripts", "qemu-stability-tests.py"))
stability = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(stability)

from PIL import Image  # noqa: E402
import r5_try_image

W, H = stability.W, stability.H
# Writan's window (the guest sets this frame) and its Edit menu title
WRITAN = (40, 40, 1000, 760)
EDIT_MENU = (WRITAN[0] + 54, WRITAN[1] + 16)
PAGE_POINT = (420, 430)
COMPARE = (60, 140, 700, 740)


def test_picture():
    # saturated stripes, so a stale copy of them is easy to find
    picture = Image.new("RGB", (600, 340), (255, 255, 255))
    colors = [(230, 30, 30), (30, 160, 40), (30, 60, 220), (240, 200, 0)]
    for y in range(340):
        for x in range(600):
            picture.putpixel((x, y), colors[((x + y) // 24) % 4])
    data = io.BytesIO()
    picture.save(data, "PNG")
    return data.getvalue()


def test_document():
    w = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
    paragraph = ("<w:p><w:r><w:t>Line %d of the scroll test, with words "
                 "enough to fill the width of the page.</w:t></w:r></w:p>")
    picture = (
        '<w:p><w:r><w:drawing><wp:inline><wp:extent cx="5400000" '
        'cy="3060000"/><wp:docPr id="1" name="stripes"/><a:graphic>'
        '<a:graphicData uri="http://schemas.openxmlformats.org/drawingml/'
        '2006/picture"><pic:pic><pic:blipFill><a:blip r:embed="rIdImage"/>'
        '</pic:blipFill></pic:pic></a:graphicData></a:graphic></wp:inline>'
        '</w:drawing></w:r></w:p>')
    body = "".join(paragraph % i for i in range(1, 5)) + picture + "".join(
        paragraph % i for i in range(5, 60))
    document = (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<w:document xmlns:w="' + w + '"'
        ' xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/'
        'relationships"'
        ' xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/'
        'wordprocessingDrawing"'
        ' xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"'
        ' xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/'
        'picture"><w:body>' + body + "</w:body></w:document>")
    types = (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<Types xmlns="http://schemas.openxmlformats.org/package/2006/'
        'content-types">'
        '<Default Extension="rels" ContentType="application/'
        'vnd.openxmlformats-package.relationships+xml"/>'
        '<Default Extension="xml" ContentType="application/xml"/>'
        '<Default Extension="png" ContentType="image/png"/>'
        '<Override PartName="/word/document.xml" ContentType="application/'
        'vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"'
        '/></Types>')
    rels = (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/'
        'relationships"><Relationship Id="rId1" Type="http://schemas.'
        'openxmlformats.org/officeDocument/2006/relationships/officeDocument"'
        ' Target="word/document.xml"/></Relationships>')
    document_rels = (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/'
        'relationships"><Relationship Id="rIdImage" Type="http://schemas.'
        'openxmlformats.org/officeDocument/2006/relationships/image"'
        ' Target="media/stripes.png"/></Relationships>')
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("[Content_Types].xml", types)
        archive.writestr("_rels/.rels", rels)
        archive.writestr("word/document.xml", document)
        archive.writestr("word/_rels/document.xml.rels", document_rels)
        archive.writestr("word/media/stripes.png", test_picture())
    return data.getvalue()


class Run:
    def __init__(self, qmp, out):
        self.qmp = qmp
        self.out = out
        self.raw = []

    def dump(self, name):
        # fast: the PPM only; converted at the end
        path = os.path.join(self.out, name + ".ppm")
        self.qmp.call("screendump", filename=path)
        self.raw.append(path)
        return path

    def image(self, path):
        for _ in range(20):
            try:
                return Image.open(path).convert("RGB")
            except Exception:
                time.sleep(0.1)
        return None

    def key(self, name):
        self.qmp.call("send-key", keys=[{"type": "qcode", "data": name}])

    def wheel(self, direction, count, gap):
        for _ in range(count):
            for down in (True, False):
                self.qmp.call("input-send-event", events=[
                    {"type": "btn", "data": {"down": down,
                                             "button": "wheel-" + direction}}])
            time.sleep(gap)

    def convert(self):
        for path in self.raw:
            try:
                Image.open(path).save(path[:-4] + ".png")
                os.remove(path)
            except Exception as error:
                print("png:", path, error)


def bands(image, box):
    # rows with text: many pixels far from the row's most common colour
    left, top, right, bottom = box
    rows = []
    for y in range(top, bottom):
        pixels = [image.getpixel((x, y)) for x in range(left, right)]
        mode = max(set(pixels), key=pixels.count)
        ink = sum(1 for p in pixels
                  if sum(abs(a - b) for a, b in zip(p, mode)) > 120)
        rows.append(ink)
    found = []
    start = None
    for i, ink in enumerate(rows + [0]):
        if ink > 2 and start is None:
            start = i
        elif ink <= 2 and start is not None:
            if i - start >= 5:
                found.append((top + start, top + i - 1))
            start = None
    return found


def ink(image, box):
    left, top, right, bottom = box
    pixels = [image.getpixel((x, y)) for y in range(top, bottom + 1)
              for x in range(left, right)]
    mode = max(set(pixels), key=pixels.count)
    return sum(1 for p in pixels
               if sum(abs(a - b) for a, b in zip(p, mode)) > 120)


def menu_box(before, opened):
    """The open menu: the changed pixels connected to a point just under
    the menu title. The pointer is in the same place in both shots, and the
    threshold is low, because the menu's background is close to what lies
    under it (a light toolbar, a white page)."""
    step = 2

    def changed(x, y):
        a = before.getpixel((x, y))
        b = opened.getpixel((x, y))
        return sum(abs(p - q) for p, q in zip(a, b)) > 12

    top_limit = EDIT_MENU[1] + 12
    seed = None
    for y in range(top_limit, top_limit + 60, step):
        for x in range(EDIT_MENU[0] - 10, EDIT_MENU[0] + 40, step):
            if changed(x, y):
                seed = (x, y)
                break
        if seed is not None:
            break
    if seed is None:
        return None
    seen = {seed}
    todo = [seed]
    left, top, right, bottom = seed[0], seed[1], seed[0], seed[1]
    while todo:
        x, y = todo.pop()
        left, top = min(left, x), min(top, y)
        right, bottom = max(right, x), max(bottom, y)
        for nx, ny in ((x + step, y), (x - step, y), (x, y + step),
                       (x, y - step)):
            if (nx, ny) in seen or not (0 <= nx < W and top_limit <= ny < H):
                continue
            seen.add((nx, ny))
            if changed(nx, ny):
                todo.append((nx, ny))
    return (left, top, right, bottom)


def inside_menu(image, found):
    """The menu's own background inside the changed region: each edge moves
    in past the shadow and the border, until that line is mostly the
    menu's background colour (the most common colour in the region)."""
    left, top, right, bottom = found
    pixels = [image.getpixel((x, y)) for y in range(top, bottom, 3)
              for x in range(left, right, 3)]
    background = max(set(pixels), key=pixels.count)

    def mostly_background(points):
        points = list(points)
        near = sum(1 for p in points
                   if max(abs(a - b) for a, b in
                          zip(image.getpixel(p), background)) <= 6)
        return near >= 0.7 * len(points)

    for _ in range(24):
        if mostly_background((left, y) for y in range(top, bottom)):
            break
        left += 1
    for _ in range(24):
        if mostly_background((right, y) for y in range(top, bottom)):
            break
        right -= 1
    for _ in range(24):
        if mostly_background((x, top) for x in range(left, right)):
            break
        top += 1
    for _ in range(24):
        if mostly_background((x, bottom) for x in range(left, right)):
            break
        bottom -= 1
    # one more pixel: the edge line itself may still carry the border's
    # anti-aliasing
    return (left + 1, top + 1, right - 1, bottom - 1)


def dark(image, box):
    # the darkest pixel's brightness: an enabled item's text is dark, a
    # disabled one's grey
    left, top, right, bottom = box
    return min(sum(image.getpixel((x, y))) // 3
               for y in range(top, bottom + 1) for x in range(left, right))


def black_rows(image, box):
    # a black flash fills rows; text never does
    left, top, right, bottom = box
    count = 0
    for y in range(top, bottom + 1, 2):
        row = [image.getpixel((x, y)) for x in range(left, right, 2)]
        if row and sum(1 for p in row if max(p) < 24) > 0.6 * len(row):
            count += 1
    return count


def menu_test(run, report):
    qmp = run.qmp
    # the pointer on the title before the shot, so it is the same in both
    qmp.move(EDIT_MENU[0], EDIT_MENU[1])
    time.sleep(1)
    before = run.image(run.dump("menu-before"))
    qmp.click(EDIT_MENU[0], EDIT_MENU[1])
    opening = [run.dump("menu-open-%02d" % i) for i in range(12)]
    time.sleep(2)
    opened = run.image(run.dump("menu-open"))
    found = menu_box(before, opened)
    if found is None or found[2] - found[0] < 40 or found[3] - found[1] < 40:
        report.append("menu: FAIL the menu did not open (%s)" % (found,))
        run.key("esc")
        return
    # inside the border and the shadow
    box = inside_menu(opened, found)
    report.append("menu: box %s" % (box,))
    rows = bands(opened, box)
    report.append("menu: text rows %s" % rows[:12])
    # hover between two items that can be chosen: a disabled item (Undo,
    # Redo) gets no highlight
    enabled = [row for row in rows
               if dark(opened, (box[0], row[0], box[2], row[1])) < 110]
    report.append("menu: enabled rows %s" % enabled[:12])
    if len(enabled) < 2:
        report.append("menu: FAIL fewer than two enabled items found")
        run.key("esc")
        return
    one = enabled[0]
    two = enabled[1]
    x = (box[0] + box[2]) // 2
    centers = [(one[0] + one[1]) // 2, (two[0] + two[1]) // 2]
    hovering = []
    for step in range(14):
        qmp.move(x, centers[step % 2])
        for burst in range(3):
            hovering.append(run.dump("menu-hover-%02d-%d" % (step, burst)))
        time.sleep(0.15)
    time.sleep(1)
    run.dump("menu-hover-end")
    run.key("esc")
    time.sleep(1)

    # every shot: both items have their text, and no black in the menu
    def check(paths, label):
        values = []
        for path in paths:
            shot = run.image(path)
            if shot is None:
                continue
            a = ink(shot, (box[0], one[0] - 1, box[2], one[1] + 1))
            b = ink(shot, (box[0], two[0] - 1, box[2], two[1] + 1))
            black = black_rows(shot, box)
            values.append((os.path.basename(path)[:-4], a, b, black))
        if not values:
            report.append("%s: FAIL no shots" % label)
            return
        high_a = max(v[1] for v in values)
        high_b = max(v[2] for v in values)
        bad = [v for v in values if v[1] < 0.5 * high_a
               or v[2] < 0.5 * high_b or v[3] > 0]
        report.append("%s: %d shots, item ink %d..%d / %d..%d, %s" % (
            label, len(values), min(v[1] for v in values), high_a,
            min(v[2] for v in values), high_b,
            "PASS" if not bad else "FAIL %d shots: %s" % (
                len(bad), ", ".join("%s(%d,%d,black %d)" % v
                                    for v in bad[:8]))))

    # the open burst: shots before the menu was there do not count
    shown = []
    for path in opening:
        shot = run.image(path)
        if shot is not None and shot.getpixel((x, centers[0])) != \
                before.getpixel((x, centers[0])):
            shown.append(path)
    report.append("menu open: %d of %d shots after the menu appeared"
                  % (len(shown), len(opening)))
    check(shown, "menu open")
    check(hovering, "menu hover")


def compare(run, report, first, second, label):
    a = run.image(first)
    b = run.image(second)
    left, top, right, bottom = COMPARE
    differ = 0
    rows = set()
    for y in range(top, bottom):
        for x in range(left, right):
            p = a.getpixel((x, y))
            q = b.getpixel((x, y))
            if max(abs(i - j) for i, j in zip(p, q)) > 40:
                differ += 1
                rows.add(y)
    # the caret blinks: a few pixels may differ
    report.append("%s: %d pixels differ in %d rows %s" % (
        label, differ, len(rows), "PASS" if differ < 150 else "FAIL"))


STRIPES = ((230, 30, 30), (30, 160, 40), (30, 60, 220), (240, 200, 0))


def stripes(image, box):
    # near one of the picture's colours: it is scaled to the page and
    # colour converted, so no pixel has the exact value
    left, top, right, bottom = box
    return sum(1 for y in range(top, bottom, 2) for x in range(left, right, 2)
               if any(max(abs(a - b) for a, b in
                          zip(image.getpixel((x, y)), color)) <= 40
                      for color in STRIPES))


def scroll_test(run, report):
    qmp = run.qmp
    qmp.move(PAGE_POINT[0], PAGE_POINT[1])
    time.sleep(2)
    top0 = run.dump("scroll-top-0")
    run.wheel("down", 12, 0.12)
    time.sleep(3)
    down = run.dump("scroll-down")
    run.wheel("up", 12, 0.12)
    time.sleep(3)
    top1 = run.dump("scroll-top-1")
    run.wheel("down", 12, 0.02)
    run.wheel("up", 12, 0.02)
    time.sleep(3)
    top2 = run.dump("scroll-top-2")
    on_top = stripes(run.image(top0), COMPARE)
    on_down = stripes(run.image(down), COMPARE)
    # the picture must be on screen, and the scroll must move it
    report.append("scroll: stripe pixels top %d, down %d %s" % (
        on_top, on_down, "PASS" if on_top > 5000 and on_down != on_top
        else "FAIL"))
    compare(run, report, top0, top1, "scroll slow, back at the top")
    compare(run, report, top0, top2, "scroll fast, back at the top")


def about_test(run, report, path):
    shot = run.image(path)
    # the header card's pebble: left of "R5 Operating System"; the window
    # is at (100, 80); count blue pebble pixels in the card's left part
    blue = sum(1 for y in range(90, 260) for x in range(330, 470)
               if shot.getpixel((x, y))[2] > 200
               and shot.getpixel((x, y))[0] < 120)
    report.append("about: pebble blue pixels %d %s" % (
        blue, "PASS" if blue > 150 else "FAIL"))


KEYS = {" ": "spc", "\n": "ret", "-": "minus", "/": "slash",
        ".": "dot", "_": "shift-minus"}


def type_text(qmp, text):
    for char in text:
        key = KEYS.get(char, char)
        qmp.call("human-monitor-command",
                 **{"command-line": "sendkey " + key})
        time.sleep(0.08)


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    source, out = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "skia.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)
    shutil.copyfile(source, image)
    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    with open(os.path.join(ROOT, "scripts", "skia-cpu-fixes-guest.sh"),
              newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "stabtest"), "w", newline="\n") as handle:
        handle.write(guest)
    with open(os.path.join(stage, "UserBootscript"), "w",
              newline="\n") as handle:
        handle.write("#!/bin/sh\n/bin/sh /boot/home/users/user/stabtest "
                     "> /boot/home/users/user/stabtest.txt 2>&1 &\n")
    with open(os.path.join(stage, "radeon_hd"), "w", newline="\n") as handle:
        handle.write(os.environ.get(
            "SKIA_RADEON",
            "gpu_draw true;gpu_compositor_lavapipe true;gpu_debug true")
            .replace(";", "\n") + "\n")
    with open(os.path.join(stage, "scroll-test.docx"), "wb") as handle:
        handle.write(test_document())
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
        "rm myfs/home/users/user/scroll-test.docx",
        "cp :%s/scroll-test.docx myfs/home/users/user/scroll-test.docx" % stage]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(stability.bfs, image, stage)
    text = stability.bfs(image, commands)
    if "Unmounting FS failed" in text or "scroll-test.docx" not in \
            stability.bfs(image, ["ls myfs/home/users/user"]):
        print(text)
        print("FAIL bfs_shell did not plant the files")
        return 1
    print("planted")

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-skia-cpu-fixes",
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
    report = []
    try:
        qmp = stability.Qmp(qmp_path)
        run = Run(qmp, out)
        boot = time.time()
        started = False
        clicks = [(120, 912, 584), (135, 640, 474), (180, 912, 584),
                  (195, 640, 474)]
        seen = 0
        crash = None
        about = None
        deadline = time.time() + 1500
        while time.time() < deadline and qemu.poll() is None:
            time.sleep(0.5)
            if not started:
                if clicks and time.time() - boot >= clicks[0][0]:
                    _, x, y = clicks.pop(0)
                    qmp.click(x, y)
                if time.time() - boot > 400:
                    run.dump("no-session")
                    report.append("FAIL no session after 400 s")
                    break
            try:
                with open(serial, errors="replace") as handle:
                    lines = [line.strip() for line in handle
                             if "stab:" in line or "PANIC" in line
                             or "KERN: debugger" in line
                             or "entered the debugger" in line]
            except OSError:
                lines = []
            for line in lines[seen:]:
                seen += 1
                print(line)
                if "entered the debugger" in line and crash is None:
                    # the CLI debugger waits on the screen: save a report
                    # with the registers, read back from the image below
                    crash = line
                    report.append("FAIL " + line)
                    time.sleep(8)
                    type_text(qmp, "save-report /boot/home/users/user/crash.report\n")
                    time.sleep(25)
                    run.dump("crash")
                    deadline = time.time()
                elif "stab: start" in line:
                    started = True
                elif "stab: shot about" in line:
                    about = run.dump("about")
                elif line.endswith("stab: menu"):
                    menu_test(run, report)
                elif line.endswith("stab: scroll"):
                    scroll_test(run, report)
                elif "stab: draw:" in line or "stab: writan:" in line \
                        or "stab: churn:" in line or "stab: memory" in line \
                        or "stab: syslog:" in line or "KERN" in line \
                        or "PANIC" in line:
                    report.append(line[line.index("stab:"):]
                                  if "stab:" in line else line)
                if line.endswith("stab: done"):
                    deadline = time.time()
        if about is not None:
            about_test(run, report, about)
        report.append("boot to end %.0f s" % (time.time() - boot))
    finally:
        qemu.terminate()
        try:
            qemu.wait(timeout=15)
        except subprocess.TimeoutExpired:
            qemu.kill()
        try:
            run.convert()
        except NameError:
            pass
        if crash is not None and os.path.exists(image):
            text = stability.bfs(image, ["cat myfs/home/users/user/crash.report"])
            with open(os.path.join(out, "crash.report"), "w") as handle:
                handle.write(text)
        if os.path.exists(image):
            os.remove(image)
        shutil.rmtree(stage, ignore_errors=True)
    with open(os.path.join(out, "report.txt"), "w") as handle:
        handle.write("\n".join(report) + "\n")
    print("\n".join(report))
    return 0


if __name__ == "__main__":
    sys.exit(main())
