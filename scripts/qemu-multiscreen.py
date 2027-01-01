#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""The extended desktop in QEMU (docs/DISPLAY-CORE.md, "Extended desktop").
Run in WSL on a private copy of r5-os.image:
  scripts/qemu-multiscreen.py IMAGE OUT [plain]
It copies IMAGE to OUT/ms.image and boots it in QEMU (KVM). QEMU has no
AMD display, so the accelerant's further outputs are not there; the run
checks that nothing breaks and that app_server's multi-screen layers work
with the test screen in memory:
- default: plants the radeon_hd settings "multi_screen true" and
  "multi_screen_test_output 1280x720" and scripts/multiscreen-guest.sh,
  which puts a StyledEdit window across the seam and opens the Display
  page; screendumps of the main screen, and the test screen's own pictures
  (r5-screen-*.ppm) copied out of the image afterwards;
- "plain": no settings at all; one screendump of the desktop after 120 s.
It copies the syslog and the guest's notes to OUT.

R5_MS_GUEST names another guest script (for example
scripts/multiscreen-origin-guest.sh). Besides "shot NAME" the guest can
ask the host for input on the serial port: "key alt+esc" (QEMU key names,
"+" between keys pressed together), "click left" or "click right" (a
button at the pointer's place), "tap X Y" (the pointer to pixel X,Y of the
main screen, through the USB tablet, which input_server maps onto the main
screen; R5_MS_MAIN gives its size, 1280x800) and "rel DX DY" (relative
steps of a second USB mouse, to reach a screen beside the main one; the
pointer speed setting scales them).
R5_MS_DEADLINE is the time limit in seconds (600).
R5_MS_ROOT names a script that a launch job runs as root once the volumes
are mounted, for what the guest may not do (the test screen's pictures in
/tmp are app_server's own). When the guest says "fail TEXT" the run goes on
and ends with exit 1.
R5_MS_TEST is the size of the test screen (1280x720). R5_MS_FILE is a file
that is put into the image as /boot/home/users/user/mstest-file.

R5_MS_TOUCH=1 adds a touch screen (virtio-multitouch-pci) to the main screen;
the mouse stays. Then the guest can also ask for:
- "touch STEP...", one finger: "X,Y" puts it there (or moves it there at
  once), ">X,Y,MS" slides it there in MS milliseconds, a number waits so many
  milliseconds, "up" lifts it. A finger that is not lifted stays down.
  More fingers: "X,Y+X2,Y2" and ">X,Y+X2,Y2,MS", and "up2" lifts the second.
- "drag X Y X2 Y2": the same slide with the mouse and its left button.
- "differs A B X0 Y0 X1 Y1 N" and "same A B X0 Y0 X1 Y1 N": screendumps A and B
  must differ in at least (at most) N pixels of that part of the screen.
A step that QEMU refuses or a comparison that does not hold makes the run
fail. scripts/touch-guest.sh is the guest side of the touch screen test.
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
GUEST = os.environ.get("R5_MS_GUEST") or os.path.join(
    ROOT, "scripts", "multiscreen-guest.sh")


def bfs(image, commands):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, image], input=text, capture_output=True,
                         text=True, timeout=120)
    return run.stdout + run.stderr


def main_size():
    return tuple(int(v) for v in os.environ.get(
        "R5_MS_MAIN", "1280x800").split("x"))


def pixels(text):
    """[(1, 2), (3, 4)] of "1,2+3,4"."""
    return [tuple(int(v) for v in place.split(","))
            for place in text.split("+")]


def slide(starts, ends, duration, move):
    """Calls move() every 10 ms on the way with the place of each finger; on
    time, also when the host is slow, because the speed is what decides whether
    a page glides on."""
    begin = time.monotonic()
    done = 0.0
    while done < 1:
        time.sleep(0.01)
        done = min(1.0, (time.monotonic() - begin) * 1000 / max(duration, 1))
        move(*[(round(start[0] + (end[0] - start[0]) * done),
                round(start[1] + (end[1] - start[1]) * done))
               for start, end in zip(starts, ends)])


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
        self.tracking = 0
        # the fingers that are down: slot to (tracking id, x, y)
        self.down = {}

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
        self.call("send-key", keys=[{"type": "qcode", "data": part}
                                    for part in name.split("+")])

    def tap(self, x, y):
        width, height = main_size()
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x",
                                     "value": x * 32767 // (width - 1)}},
            {"type": "abs", "data": {"axis": "y",
                                     "value": y * 32767 // (height - 1)}}])
        time.sleep(0.3)

    def rel(self, dx, dy):
        # Small steps: less pointer acceleration than one large jump.
        steps = max(abs(dx), abs(dy)) // 10 + 1
        for i in range(steps):
            sx = dx * (i + 1) // steps - dx * i // steps
            sy = dy * (i + 1) // steps - dy * i // steps
            self.call("input-send-event", events=[
                {"type": "rel", "data": {"axis": "x", "value": sx}},
                {"type": "rel", "data": {"axis": "y", "value": sy}}])
            time.sleep(0.02)
        time.sleep(0.3)

    def click(self, button):
        for down in (True, False):
            self.call("input-send-event", events=[{
                "type": "btn", "data": {"down": down, "button": button}}])
            time.sleep(0.15)

    def send(self, events, device=None):
        """Sends input; "device" is the display a touch screen belongs to."""
        arguments = {"events": events}
        if device is not None:
            arguments["device"] = device
        reply = self.call("input-send-event", **arguments)
        if "error" in reply:
            raise RuntimeError(reply["error"].get("desc", "input refused"))

    def fingers(self, *places):
        """Finger 1, 2, ... at these pixels, down if they were not."""
        width, height = main_size()
        events = []
        if not self.down:
            events.append(
                {"type": "btn", "data": {"down": True, "button": "touch"}})
        for slot, (x, y) in enumerate(places):
            if slot not in self.down:
                self.tracking += 1
                events.append({"type": "mtt", "data": {
                    "type": "begin", "slot": slot,
                    "tracking-id": self.tracking, "axis": "x", "value": 0}})
            number = self.down.get(slot, (self.tracking,))[0]
            # QEMU sends a place without its slot, so this names the finger:
            # without it, every place goes to the finger that was named last.
            events.append({"type": "mtt", "data": {
                "type": "update", "slot": slot, "tracking-id": number,
                "axis": "x", "value": 0}})
            for axis, value in (("x", x * 32767 // (width - 1)),
                                ("y", y * 32767 // (height - 1))):
                events.append({"type": "mtt", "data": {
                    "type": "data", "slot": slot, "tracking-id": number,
                    "axis": axis, "value": value}})
            self.down[slot] = (number, x, y)
        self.send(events, "video0")

    def lift(self, slots):
        events = []
        for slot in slots:
            events.append({"type": "mtt", "data": {
                "type": "end", "slot": slot, "tracking-id": -1, "axis": "x",
                "value": 0}})
            self.down.pop(slot, None)
        if not self.down:
            events.append(
                {"type": "btn", "data": {"down": False, "button": "touch"}})
        self.send(events, "video0")

    def touch(self, steps):
        for step in steps:
            if step == "up":
                self.lift(sorted(self.down))
            elif step.startswith("up"):
                self.lift([int(step[2:]) - 1])
            elif step.startswith(">"):
                way, duration = step[1:].rsplit(",", 1)
                ends = pixels(way)
                starts = [self.down[slot][1:] for slot in range(len(ends))]
                slide(starts, ends, int(duration), self.fingers)
            elif "," in step:
                self.fingers(*pixels(step))
            else:
                time.sleep(int(step) / 1000)

    def drag(self, x, y, x2, y2):
        width, height = main_size()

        def move(place):
            px, py = place
            self.send([
                {"type": "abs", "data": {
                    "axis": "x", "value": px * 32767 // (width - 1)}},
                {"type": "abs", "data": {
                    "axis": "y", "value": py * 32767 // (height - 1)}}])

        move((x, y))
        time.sleep(0.2)
        self.send([{"type": "btn", "data": {"down": True, "button": "left"}}])
        slide([(x, y)], [(x2, y2)], 300, move)
        time.sleep(0.1)
        self.send([{"type": "btn", "data": {"down": False, "button": "left"}}])

    def dump(self, path):
        self.call("screendump", filename=path)
        time.sleep(0.5)
        return to_png(path)


def to_png(ppm):
    try:
        from PIL import Image
        Image.open(ppm).save(ppm[:-4] + ".png")
        os.remove(ppm)
        return ppm[:-4] + ".png"
    except Exception:
        return ppm


def plain_picture(path):
    """True when the picture has (almost) one colour: no desktop drawn."""
    try:
        from PIL import Image
    except ImportError:
        return False
    colours = Image.open(path).convert("RGB").getcolors(maxcolors=64)
    return colours is not None and len(colours) <= 2


def changed_pixels(out, words):
    """How many pixels of X0 Y0 X1 Y1 differ between two screendumps."""
    from PIL import Image, ImageChops
    box = tuple(int(v) for v in words[2:6])
    pictures = [Image.open(os.path.join(out, name + ".png")).convert("RGB")
                .crop(box) for name in words[:2]]
    difference = ImageChops.difference(*pictures).convert("L")
    return sum(difference.point(lambda v: 1 if v > 12 else 0).getdata())


def main():
    args = sys.argv[1:]
    if len(args) not in (2, 3):
        print(__doc__)
        return 2
    source, out = args[0], args[1]
    plain = len(args) == 3 and args[2] == "plain"
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "ms.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)

    print("copying", source)
    shutil.copyfile(source, image)
    drivers = "myfs/system/settings/kernel/drivers"
    boot = "myfs/home/users/user/config/settings/boot"
    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    files = {"kernel": (drivers + "/kernel",
                        "syslog_time_stamps true\nsyslog_max_size 4M\n")}
    if not plain:
        with open(GUEST, newline="") as f:
            guest = f.read().replace("\r\n", "\n")
        files.update({
            # R5_MS_EXTRA: more radeon_hd lines, "|" between them, for
            # example "multi_screen_place R5-0000-1 -1280 0" (the test
            # screen left of the main screen at start).
            "radeon_hd": (drivers + "/radeon_hd",
                          "multi_screen true\n"
                          "multi_screen_test_output "
                          + os.environ.get("R5_MS_TEST", "1280x720") + "\n"
                          + "".join(line + "\n" for line in os.environ.get(
                              "R5_MS_EXTRA", "").split("|") if line)),
            "UserBootscript": (boot + "/UserBootscript",
                               "#!/bin/sh\n/bin/sh /boot/home/users/user/mstest"
                               " > /boot/home/users/user/mstest.txt 2>&1 &\n"),
            "mstest": ("myfs/home/users/user/mstest", guest),
        })
    commands = ["mkdir myfs/system/settings/kernel", "mkdir " + drivers,
                "mkdir " + boot]
    for name, (target, text) in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as f:
            f.write(text)
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target)]
    if os.environ.get("R5_MS_FILE") and not plain:
        shutil.copyfile(os.environ["R5_MS_FILE"],
                        os.path.join(stage, "mstest-file"))
        commands += ["cp :%s/mstest-file myfs/home/users/user/mstest-file"
                     % stage, "chmod 644 myfs/home/users/user/mstest-file"]
    if os.environ.get("R5_MS_ROOT") and not plain:
        # as STAB_ROOT of qemu-stability-tests.py
        launch = "myfs/system/settings/launch"
        with open(os.environ["R5_MS_ROOT"], newline="") as f:
            root = f.read().replace("\r\n", "\n")
        job = ("job x-vnd.R5OS-ms-root {\n"
               "\tlaunch /bin/sh /boot/home/users/user/msroot\n"
               "\ton initial_volumes_mounted\n"
               "}\n")
        for name, text in (("msroot", root), ("ms-root-job", job)):
            with open(os.path.join(stage, name), "w", newline="\n") as f:
                f.write(text)
        commands += ["mkdir " + launch, "rm %s/ms-root" % launch,
                     "cp :%s/ms-root-job %s/ms-root" % (stage, launch),
                     "rm myfs/home/users/user/msroot",
                     "cp :%s/msroot myfs/home/users/user/msroot" % stage]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        print("FAIL bfs_shell did not write the image")
        return 1
    print("planted", ", ".join(files))

    touch = os.environ.get("R5_MS_TOUCH") == "1" and not plain
    # The touch screen is bound to the display, so that the buttons of the
    # mouse do not end up at the touch screen.
    display = ["-vga", "none", "-device", "VGA,id=video0",
               "-device", "virtio-multitouch-pci,display=video0"] \
        if touch else ["-vga", "std"]
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-multiscreen",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        *display, "-usb", "-device",
        os.environ.get("R5_MS_POINTER", "usb-tablet"),
        "-device", "usb-mouse",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial, "-qmp", "unix:%s,server,nowait"
        % qmp_path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    result = 1
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        start = time.time()
        if plain:
            # Past the first-start window, then the desktop.
            while time.time() - start < 120:
                time.sleep(15)
                qmp.key("ret")
            shot = qmp.dump(os.path.join(out, "plain.ppm"))
            result = 1 if plain_picture(shot) else 0
            print("plain desktop:", "FAIL (one colour)" if result else "drawn")
        else:
            seen = 0
            started = False
            failed = False
            next_enter = start + 30
            deadline = start + int(os.environ.get("R5_MS_DEADLINE", "600"))
            while time.time() < deadline:
                time.sleep(0.5)
                try:
                    with open(serial, errors="replace") as f:
                        # a line the guest is still writing waits
                        lines = [l.strip() for l in f
                                 if "mstest:" in l and l.endswith("\n")]
                except OSError:
                    lines = []
                if not started and time.time() >= next_enter:
                    qmp.key("ret")
                    next_enter = time.time() + 15
                done = False
                for line in lines[seen:]:
                    seen += 1
                    words = line[line.index("mstest:") + 7:].split()
                    if not words:
                        continue
                    print(" ".join(words))
                    if words[0] == "start":
                        started = True
                    elif words[0] == "shot" and len(words) > 1:
                        shot = qmp.dump(os.path.join(out, words[1] + ".ppm"))
                        if plain_picture(shot):
                            print("  %s: one colour" % words[1])
                    elif words[0] == "key" and len(words) > 1:
                        qmp.key(words[1])
                    elif words[0] == "click" and len(words) > 1:
                        qmp.click(words[1])
                    elif words[0] == "tap" and len(words) > 2:
                        qmp.tap(int(words[1]), int(words[2]))
                    elif words[0] == "rel" and len(words) > 2:
                        qmp.rel(int(words[1]), int(words[2]))
                    elif words[0] in ("touch", "drag"):
                        try:
                            if words[0] == "touch":
                                qmp.touch(words[1:])
                            else:
                                qmp.drag(*(int(v) for v in words[1:5]))
                        except (RuntimeError, ValueError) as error:
                            print("FAIL %s: %s" % (words[0], error))
                            failed = True
                    elif words[0] in ("differs", "same"):
                        count = changed_pixels(out, words[1:])
                        limit = int(words[7])
                        good = count >= limit if words[0] == "differs" \
                            else count <= limit
                        print("  %d pixels: %s" % (count,
                              "ok" if good else "FAIL"))
                        failed = failed or not good
                    elif words[0] == "fail":
                        failed = True
                    elif words[0] == "done":
                        done = True
                if done:
                    result = 1 if failed else 0
                    break
            else:
                print("FAIL the guest did not finish in time")
        qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()

    listing = bfs(image, ["ls myfs/home/users/user/mstests"]) if not plain else ""
    copies = ["cp myfs/system/var/log/syslog :%s/syslog" % out]
    if not plain:
        copies.append("cp myfs/home/users/user/mstests/notes.txt :%s/notes.txt" % out)
        copies.append("cp myfs/home/users/user/mstest.txt :%s/mstest.txt" % out)
        for word in listing.split():
            if word.startswith("r5-screen-") and word.endswith(".ppm"):
                copies.append("cp myfs/home/users/user/mstests/%s :%s/%s"
                              % (word, out, word))
    bfs(image, copies)
    for name in os.listdir(out):
        if name.startswith("r5-screen-") and name.endswith(".ppm"):
            print("test screen picture:", to_png(os.path.join(out, name)))
    os.remove(image)
    return result


if __name__ == "__main__":
    sys.exit(main())
