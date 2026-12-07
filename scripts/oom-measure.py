#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
"""Fill the guest's memory on purpose and check the out-of-memory handling
(docs/KERNEL.md, "Out of memory") on a private copy of r5-os.image.

Does not call scripts/run-qemu-r5.sh and does not stop another QEMU.

    python3 scripts/oom-measure.py --label run1 --image <copy of r5-os.image>

Plants distro/tests/kernel/oom_hog.cpp (cross-compiled here) and
scripts/oom-guest.sh, boots with KVM, presses Enter at Sign in, takes a
screenshot when the guest says so, and checks:

- no kernel panic (no "PANIC" or "kdebug>" on the serial line);
- oom_hog was closed by the killer, exactly one team closed;
- app_server and the registrar kept their team.

Logs and the screenshot land in generated/oom/<label>/. The private image
copy is removed at the end (pass --keep to leave it).
"""

import json
import os
import shutil
import socket
import subprocess
import sys
import threading
import time

sys.stdout.reconfigure(line_buffering=True)

BASE = os.environ.get("R5_WSL_BASE", "/home/nickr/r5os")
HAIKU = os.path.join(BASE, "haiku")
IMAGE = HAIKU + "/generated.x86_64/r5-os.image"
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
CXX = (HAIKU + "/generated.x86_64/cross-tools-x86_64/bin/"
       "x86_64-unknown-haiku-g++")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "oom-guest.sh")
SOURCE = os.path.join(ROOT, "distro", "tests", "kernel", "oom_hog.cpp")
LINKCATKEYS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
               "locale/linkcatkeys")
CATALOG_DIR = os.path.join(ROOT, "distro", "catalogs", "servers",
                           "notification")
LOCALE_SOURCE = os.path.join(ROOT, "distro", "tests", "kernel",
                             "oom_locale.cpp")


def bfs(image, commands, timeout=180):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, image], input=text, capture_output=True,
                         text=True, timeout=timeout)
    return run.stdout + run.stderr


def test_catalog(language, stage):
    """A test catalog of the notification server with every translated text
    of <language>.po, the fuzzy ones (drafts no person checked yet) too. The
    build leaves those out; this proves the path from the kernel to the
    translated text on screen without shipping a draft."""
    sys.path.insert(0, os.path.join(ROOT, "scripts"))
    import catalogs
    from pathlib import Path
    header, entries = catalogs.read_catkeys(Path(CATALOG_DIR) / "en.catkeys")
    _, translations = catalogs.read_po(
        Path(CATALOG_DIR) / (language + ".po"))
    result = []
    for (context, source, _), fields in zip(catalogs.po_texts(entries),
                                            entries):
        text = translations.get((context, source), ("", False))[0]
        if text:
            result.append(fields[:3] + [catalogs.catkeys_escape(text)])
    keys = Path(stage) / (language + ".catkeys")
    catalogs.write_catkeys(keys, ["1", catalogs.LANGUAGE_NAMES.get(
        language, language), header[2], header[3]],
                           result)
    target = os.path.join(stage, language + ".catalog")
    run = subprocess.run([LINKCATKEYS, str(keys), "-l", language, "-s",
                          header[2], "-o", target],
                         capture_output=True, text=True)
    if run.returncode != 0:
        sys.stderr.write(run.stdout + run.stderr)
        raise SystemExit("linkcatkeys failed")
    print("test catalog", language, "with", len(result), "texts, signature",
          header[2])
    return target, header[2]


def timeline(path, start, stop, out):
    """Prints each test and out-of-memory line of the serial log with the
    seconds since QEMU started, and keeps them in <out>."""
    seen = 0
    with open(out, "w") as record:
        while not stop.is_set():
            try:
                text = serial_text(path)
            except OSError:
                text = ""
            # only whole lines: the last one may still be written
            lines = text[:text.rfind("\n") + 1].splitlines()
            for line in lines[seen:]:
                if line.startswith("oom:") or line.startswith("R5 out of"):
                    entry = "%6.1f s  %s" % (time.time() - start, line)
                    print(entry)
                    record.write(entry + "\n")
                    record.flush()
            seen = len(lines)
            time.sleep(0.5)


def serial_text(path):
    try:
        with open(path, errors="replace") as handle:
            return handle.read()
    except OSError:
        return ""


def panicked(text):
    # debug_hang enters the kernel debugger on purpose; only what came
    # before that counts
    text = text.split("Keyboard Requested Halt")[0]
    return "PANIC" in text or "kdebug>" in text


def wait_serial(path, text, timeout, qmp=None, enter_every=None):
    """True when text appears; False on timeout; None on a panic."""
    end = time.time() + timeout
    next_enter = time.time() + (enter_every or 0)
    while time.time() < end:
        log = serial_text(path)
        if text in log:
            return True
        if panicked(log):
            return None
        if qmp is not None and enter_every and time.time() >= next_enter:
            qmp.key("ret")
            next_enter = time.time() + enter_every
        time.sleep(0.5)
    return False


def ppm_to_png(ppm, png):
    """Small PPM (P6) to PNG writer, so no image library is needed."""
    import struct
    import zlib
    with open(ppm, "rb") as handle:
        data = handle.read()
    fields = []
    index = 0
    while len(fields) < 4:
        while data[index:index + 1].isspace():
            index += 1
        if data[index:index + 1] == b"#":
            while data[index:index + 1] != b"\n":
                index += 1
            continue
        start = index
        while not data[index:index + 1].isspace():
            index += 1
        fields.append(data[start:index])
    index += 1
    width, height = int(fields[1]), int(fields[2])
    pixels = data[index:index + width * height * 3]
    raw = b"".join(b"\0" + pixels[y * width * 3:(y + 1) * width * 3]
                   for y in range(height))

    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body
                + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff))

    with open(png, "wb") as handle:
        handle.write(b"\x89PNG\r\n\x1a\n")
        handle.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height,
                                                8, 2, 0, 0, 0)))
        handle.write(chunk(b"IDAT", zlib.compress(raw, 6)))
        handle.write(chunk(b"IEND", b""))


class Qmp:
    def __init__(self, path):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        for _ in range(100):
            try:
                self.sock.connect(path)
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise OSError("qmp did not come up: %s" % path)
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

    def keys(self, names):
        self.call("send-key",
                  keys=[{"type": "qcode", "data": n} for n in names])

    def type(self, text):
        names = {" ": "spc", "\n": "ret", "-": "minus"}
        for char in text:
            self.key(names.get(char, char))
            time.sleep(0.05)


def debug_hang(qmp, work, out, serial):
    """The guest hangs: screenshot, then the kernel debugger (Alt+SysRq+D)
    lists every thread and what it waits on, on the serial line."""
    shot = os.path.join(work, "hang.ppm")
    qmp.call("screendump", filename=shot)
    time.sleep(1)
    if os.path.exists(shot):
        ppm_to_png(shot, os.path.join(out, "hang.png"))
    qmp.keys(["alt", "sysrq", "d"])
    time.sleep(3)
    for command in ("paging off\n", "threads\n", "avail\n"):
        qmp.type(command)
        # the serial line is slow: give the whole list time to come out
        time.sleep(30)
    print("kernel debugger output is in", serial)


def main():
    args = sys.argv[1:]
    label = "run1"
    source = IMAGE
    keep = False
    memory = "2048"
    smp = "4"
    hogs = 1
    language = ""
    swap = "auto"
    huge = 0
    smalls = 0
    small_mb = 0
    for flag in ("--label", "--image", "--memory", "--smp", "--hogs",
                 "--language", "--swap", "--huge", "--protected-hog"):
        if flag in args:
            i = args.index(flag)
            value = args[i + 1]
            del args[i:i + 2]
            if flag == "--label":
                label = value
            elif flag == "--image":
                source = value
            elif flag == "--memory":
                memory = value
            elif flag == "--hogs":
                hogs = int(value)
            elif flag == "--language":
                language = value
            elif flag == "--huge":
                huge = int(value)
            elif flag == "--protected-hog":
                # N:MB small teams that keep their memory, then one hog
                # that the test setting r5_oom_test_protect protects
                count, size = value.split(":")
                smalls, small_mb = int(count), int(size)
            elif flag == "--swap":
                if value not in ("auto", "off"):
                    raise SystemExit("--swap auto|off")
                swap = value
            else:
                smp = value
    if "--keep" in args:
        keep = True
        args.remove("--keep")
    if args:
        raise SystemExit("unknown arguments: %s" % " ".join(args))

    # a run queued behind a build that is no longer wanted stops here
    if os.path.exists(os.path.join(BASE + "-oom", "STOP")):
        raise SystemExit("stopped: %s exists" % os.path.join(BASE + "-oom",
                                                             "STOP"))
    out = os.path.join(ROOT, "generated", "oom", label)
    os.makedirs(out, exist_ok=True)
    work = os.path.join(BASE, "oom-" + label)
    os.makedirs(work, exist_ok=True)
    image = os.path.join(work, "r5-os.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(work, "qmp.sock")

    if subprocess.run(["pgrep", "-f", "R5-oom-" + label],
                      stdout=subprocess.DEVNULL).returncode == 0:
        raise SystemExit("R5-oom-%s is already running" % label)

    # At most three QEMUs at once on the build machine: WSL runs out of
    # memory otherwise. Wait for a free place; never stop another's QEMU.
    waited = 0
    while True:
        run = subprocess.run(["pgrep", "-c", "qemu-system"],
                             capture_output=True, text=True)
        running = int(run.stdout.strip() or "0")
        if running < 3:
            break
        if waited % 300 == 0:
            print("waiting: %d QEMUs running" % running)
        time.sleep(30)
        waited += 30

    stage = os.path.join(work, "stage")
    os.makedirs(stage, exist_ok=True)
    print("compiling oom_hog")
    run = subprocess.run([CXX, "-O2", "-Wall", "-o",
                          os.path.join(stage, "oom_hog"), SOURCE],
                         capture_output=True, text=True)
    if run.returncode != 0:
        sys.stderr.write(run.stdout + run.stderr)
        raise SystemExit("oom_hog did not compile")
    # sets the person's language before the test (--language nl)
    run = subprocess.run([CXX, "-O2", "-Wall",
                          "-I" + HAIKU + "/headers/private/locale", "-o",
                          os.path.join(stage, "oom_locale"), LOCALE_SOURCE,
                          "-lbe"],
                         capture_output=True, text=True)
    if run.returncode != 0:
        sys.stderr.write(run.stdout + run.stderr)
        raise SystemExit("oom_locale did not compile")

    print("copying", source)
    if os.path.exists(image):
        os.remove(image)
    shutil.copyfile(source, image)

    with open(GUEST, newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "guest.sh"), "w", newline="\n") as handle:
        handle.write(guest)
    with open(os.path.join(stage, "hogs"), "w", newline="\n") as handle:
        handle.write("%d\n" % hogs)
    with open(os.path.join(stage, "huge"), "w", newline="\n") as handle:
        handle.write((str(huge) if huge else "") + "\n")
    with open(os.path.join(stage, "language"), "w", newline="\n") as handle:
        handle.write(language + "\n")
    with open(os.path.join(stage, "smalls"), "w", newline="\n") as handle:
        handle.write((str(smalls) if smalls else "") + "\n")
    with open(os.path.join(stage, "small_mb"), "w", newline="\n") as handle:
        handle.write((str(small_mb) if smalls else "") + "\n")
    with open(os.path.join(stage, "UserBootscript"), "w",
              newline="\n") as handle:
        handle.write("#!/bin/sh\n/bin/sh /boot/home/oom/guest.sh"
                     " > /boot/home/oom/run.txt 2>&1 &\n")
    boot = "myfs/home/config/settings/boot"
    catalog_commands = []
    if smalls:
        # The user kernel settings file replaces the system one, so
        # load_symbols (the only setting the image turns on) has to stay.
        with open(os.path.join(stage, "kernel"), "w", newline="\n") as handle:
            handle.write("load_symbols true\n"
                         "r5_oom_test_protect oom_hog\n")
        drivers = "myfs/home/config/settings/kernel/drivers"
        catalog_commands += [
            "mkdir myfs/home/config",
            "mkdir myfs/home/config/settings",
            "mkdir myfs/home/config/settings/kernel",
            "mkdir " + drivers,
            "rm %s/kernel" % drivers,
            "cp :%s/kernel %s/kernel" % (stage, drivers),
        ]
    if swap == "off":
        # the file the Virtual memory page writes; read at the next start
        with open(os.path.join(stage, "virtual_memory"), "w",
                  newline="\n") as handle:
            handle.write("vm off\n")
        folder = "myfs/system/settings"
        for part in ("kernel", "drivers"):
            folder += "/" + part
            catalog_commands.append("mkdir " + folder)
        catalog_commands += [
            "rm %s/virtual_memory" % folder,
            "cp :%s/virtual_memory %s/virtual_memory" % (stage, folder),
        ]
    if language:
        catalog, signature = test_catalog(language, stage)
        folder = "myfs/home/config/non-packaged"
        catalog_commands.append("mkdir " + folder)
        for part in ("data", "locale", "catalogs", signature):
            folder += "/" + part
            catalog_commands.append("mkdir " + folder)
        catalog_commands += [
            "rm %s/%s.catalog" % (folder, language),
            "cp :%s %s/%s.catalog" % (catalog, folder, language),
        ]
    text = bfs(image, [
        "mkdir myfs/home/oom",
        "mkdir myfs/home/config",
        "mkdir myfs/home/config/settings",
        "mkdir " + boot,
        # cp does not replace a file; the image has a UserBootscript
        "rm myfs/home/oom/oom_hog",
        "rm myfs/home/oom/guest.sh",
        "rm myfs/home/oom/hogs",
        "rm myfs/home/oom/language",
        "rm myfs/home/oom/huge",
        "cp :%s/huge myfs/home/oom/huge" % stage,
        "rm myfs/home/oom/smalls",
        "rm myfs/home/oom/small_mb",
        "cp :%s/smalls myfs/home/oom/smalls" % stage,
        "cp :%s/small_mb myfs/home/oom/small_mb" % stage,
        "rm myfs/home/oom/oom_locale",
        "cp :%s/language myfs/home/oom/language" % stage,
    ] + catalog_commands + [
        "cp :%s/oom_locale myfs/home/oom/oom_locale" % stage,
        "chmod 755 myfs/home/oom/oom_locale",
        "cp :%s/hogs myfs/home/oom/hogs" % stage,
        "rm %s/UserBootscript" % boot,
        "cp :%s/oom_hog myfs/home/oom/oom_hog" % stage,
        "cp :%s/guest.sh myfs/home/oom/guest.sh" % stage,
        "cp :%s/UserBootscript %s/UserBootscript" % (stage, boot),
        "chmod 755 myfs/home/oom/oom_hog",
        "chmod 755 myfs/home/oom/guest.sh",
        "chmod 755 %s/UserBootscript" % boot,
    ])
    if "Unmounting FS failed" in text:
        print(text)
        raise SystemExit("bfs_shell did not write the image")
    if "oom/guest.sh" not in bfs(image, ["cat %s/UserBootscript" % boot]):
        raise SystemExit("UserBootscript is not in the image")
    print("planted the test")

    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)

    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-oom-" + label,
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", memory,
        "-smp", smp, "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL)
    print("qemu pid", qemu.pid, "smp", smp, "mem", memory, "swap", swap,
          "hogs", hogs, "language", language or "default")
    stop = threading.Event()
    watcher = threading.Thread(target=timeline, args=(
        serial, time.time(), stop, os.path.join(out, "timeline.txt")),
        daemon=True)
    watcher.start()
    verdict = []
    try:
        time.sleep(2)
        qmp = Qmp(qmp_path)
        got = wait_serial(serial, "oom: start", 360, qmp, 15)
        if got is not True:
            verdict.append("FAIL guest did not start"
                           + (" (PANIC)" if got is None else " (Sign in?)"))
        else:
            # The notification shows for 10 s: a series of screenshots
            # from the moment the kernel closes the team.
            # With swap the hog fills RAM and swap first, which takes longer.
            got = wait_serial(serial, "out of memory notice: showing"
                              if hogs and not smalls
                              else "oom: screenshot-now", 900)
            if got is True and hogs and not smalls:
                for index in range(12 + 15 * (hogs - 1)):
                    shot = os.path.join(work, "notify.ppm")
                    qmp.call("screendump", filename=shot)
                    time.sleep(1)
                    if os.path.exists(shot):
                        png = os.path.join(out, "notify-%02d.png" % index)
                        ppm_to_png(shot, png)
                        os.remove(shot)
                print("screenshots", os.path.join(out, "notify-*.png"))
                # with swap the system can stall for minutes
                got = wait_serial(serial, "oom: done", 900)
            elif got is True:
                got = wait_serial(serial, "oom: done", 300)
            if got is None:
                verdict.append("FAIL kernel PANIC")
            elif got is False:
                verdict.append("FAIL guest did not finish")
                debug_hang(qmp, work, out, serial)
            else:
                time.sleep(2)
                qmp.call("system_powerdown")
                try:
                    qemu.wait(timeout=180)
                except subprocess.TimeoutExpired:
                    print("no power off after 180 s")
    finally:
        stop.set()
        if qemu.poll() is None:
            qemu.kill()
            qemu.wait()

    log = serial_text(serial)
    lines = [line for line in log.splitlines()
             if line.startswith("oom:") or "R5 out of memory" in line
             or "PANIC" in line or "oom_hog:" in line]
    for line in lines:
        if not line.startswith("oom:") and "R5 out of" not in line:
            print(line)
    if panicked(log) and "FAIL kernel PANIC" not in verdict:
        verdict.append("FAIL kernel PANIC")
    closed = [line for line in log.splitlines()
              if line.startswith("R5 out of memory:")
              and "closed team" in line]
    shown = [line for line in log.splitlines()
             if line.startswith("R5 out of memory notice: showing")]
    if smalls:
        # The protected hog holds the memory: at most 3 small teams may be
        # closed before the killer stops, the hog gets the error (exit 3).
        if len(closed) > 3:
            verdict.append("FAIL %d teams closed, at most 3 expected"
                           % len(closed))
        if any('"oom_small"' not in line for line in closed):
            verdict.append("FAIL a closed team is not oom_small")
        if ("memory is held by protected team" not in log
                and "closing teams does not give memory back" not in log):
            verdict.append("FAIL the killer did not stop")
        alive = [line for line in log.splitlines()
                 if line.startswith("oom: small teams alive:")]
        if not alive or int(alive[0].split()[4]) < smalls - 3:
            verdict.append("FAIL small teams: %s"
                           % (alive[0] if alive else "no count"))
        if "exit status 3" not in log:
            verdict.append("FAIL the protected hog did not get the error "
                           "(exit status 3)")
    elif len(closed) != hogs:
        verdict.append("FAIL %d teams closed, expected %d"
                       % (len(closed), hogs))
    elif any('"oom_hog"' not in line for line in closed):
        verdict.append("FAIL a closed team is not oom_hog")
    if not smalls and len(shown) != hogs:
        verdict.append("FAIL %d notifications, expected %d"
                       % (len(shown), hogs))
    # a program that crashed (as app_server's Lavapipe on a failed malloc)
    crashed = [line for line in log.split("Keyboard Requested Halt")[0]
               .splitlines() if "entered the debugger" in line]
    for line in crashed:
        verdict.append("FAIL crash: " + line.strip())
    # how long reservations waited for the killer (and the team list walk)
    waits = [line for line in log.splitlines()
             if line.startswith("R5 out of memory: a reservation of")]
    if waits:
        def waited(line):
            return int(line.split(" waited ")[1].split()[0])
        def walked(line):
            return int(line.split("(team list ")[1].split()[0])
        print("reservations that waited: %d, slowest %d ms, slowest team "
              "list %d ms" % (len(waits), max(map(waited, waits)),
                              max(map(walked, waits))))
    else:
        print("reservations that waited: none")
    if huge:
        answer = [line for line in log.splitlines()
                  if line.startswith("oom_hog: huge:")]
        if not answer or "Out of memory" not in answer[0]:
            verdict.append("FAIL huge request not refused: %s"
                           % (answer[0] if answer else "no answer"))
        else:
            took = int(answer[0].split(" after ")[1].split()[0])
            if took > 2000:
                verdict.append("FAIL huge request took %d ms" % took)
        if "refused at once" not in log:
            verdict.append("FAIL no 'refused at once' line from the kernel")
    if "oom: app_server same team" not in log:
        verdict.append("FAIL app_server changed team")
    if "oom: registrar same team" not in log:
        verdict.append("FAIL registrar changed team")
    if smalls and not verdict:
        print("PASS no panic, %d small team(s) closed, the killer stopped, "
              "the protected hog got the error, app_server and registrar "
              "kept their team" % len(closed))
    print("\n".join(verdict) if verdict else "" if smalls else
          "PASS no panic, %d oom_hog team(s) closed and nothing else, %d "
          "notification(s), app_server and registrar kept their team (check "
          "notify-*.png)" % (hogs, hogs))

    if not keep:
        shutil.rmtree(work, ignore_errors=True)
        print("removed the private image copy and", work)
    return 1 if verdict else 0


if __name__ == "__main__":
    sys.exit(main())
