#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""Mount an exFAT card in QEMU and run the write steps.

Works on its own copy of the image (never the shared one) and does not
stop any other QEMU. A second disk is an exFAT image. EXFAT_DRIVE=virtio attaches it with
-drive if=virtio (no flush); the default is a second IDE disk.
bfs_shell plants a system launch job that runs as root when the boot
volume is mounted. The guest prints one "exfat:" line per step on the
serial port. On "exfat: pull" an IDE run is stopped without unmounting.
A virtio run lets the guest exit and unmount, and stops on
"exfat: unmount 0". The host then checks that each closed file's valid
length is backed by bytes on the card. fsck.exfat -n is then run and
its output is printed. A step without an "ok" line fails the test, also when
the guest printed no "fail".

HAIKU_TREE is the Haiku tree (the gcc and bfs_shell live under it).
MKFS_EXFAT and FSCK_EXFAT name the host tools; otherwise they are taken
from PATH.

Usage: scripts/exfat-qemu-test.py IMAGE OUT
"""

import os
import re
import shutil
import socket
import subprocess
import sys
import time

sys.stdout.reconfigure(line_buffering=True)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def bfs(image, commands, bfs_path):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([bfs_path, image], input=text, capture_output=True,
                         text=True, timeout=120)
    return run.stdout + run.stderr


def qmp_key(path):
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    for _ in range(200):
        try:
            sock.connect(path)
            break
        except OSError:
            time.sleep(0.1)
    file = sock.makefile("rw")
    file.readline()
    def call(command, **arguments):
        message = {"execute": command}
        if arguments:
            message["arguments"] = arguments
        file.write(__import__("json").dumps(message) + "\n")
        file.flush()
        while True:
            reply = __import__("json").loads(file.readline())
            if "return" in reply or "error" in reply:
                return reply
    call("qmp_capabilities")
    return call


def check_fsck_output(returncode, stdout, stderr):
    """Verify fsck.exfat -n output only reports dirty state and the planted CritSec set.

    seed() plants one 5-entry set (0x85, 0xC0, 0xC1 "bad", 0xC2, 0xE0) in
    /CritSec. exfatprogs fsck.exfat -n reports both the 0xc2 entry and the
    trailing 0xe0 entry, plus two generic summary lines ("corrupted. directories"
    and "files corrupted 1, files fixed 0"). Those summary lines are forgiven
    only when both planted /CritSec lines appear exactly once; if either is
    missing, or if any other error or a second corrupted file appears, fail.
    """
    blob = stdout + "\n" + stderr
    lines = [line.strip() for line in blob.splitlines() if line.strip()]
    c2_hits = 0
    e0_hits = 0
    summary_corrupted = 0
    summary_counts = 0
    unexpected = []
    for line in lines:
        lower = line.lower()
        if ("dirty" in lower or "not unmounted" in lower
                or lower.startswith("exfatprogs")):
            continue
        if "/critsec:" in lower and "unknown entry type 0xc2" in lower:
            c2_hits += 1
            continue
        if "/critsec:" in lower and "unknown entry type 0xe0" in lower:
            e0_hits += 1
            continue
        if lower.endswith("files corrupted 1, files fixed 0"):
            summary_counts += 1
            continue
        if ": corrupted." in lower and "directories" in lower:
            summary_corrupted += 1
            continue
        unexpected.append(line)

    if c2_hits != 1 or e0_hits != 1:
        return (False,
                "FAIL fsck: expected planted /CritSec 0xc2 and 0xe0 lines "
                "(saw c2=%d, e0=%d)" % (c2_hits, e0_hits))
    if not lines or unexpected or summary_counts > 1 or summary_corrupted > 1:
        return (False, "FAIL fsck %d" % returncode)
    if returncode != 0:
        return (True, "fsck dirty/planted-critsec only %d" % returncode)
    return (True, "fsck clean")


def expected_steps():
    """Every step the guest scripts name. chdir only shows when it fails."""
    with open(os.path.join(ROOT, "scripts/exfat-guest.c")) as f:
        steps = re.findall(r'\bstep\("([^"]+)"', f.read())
    with open(os.path.join(ROOT, "scripts/exfat-guest.sh")) as f:
        steps += re.findall(r"(?m)^step (\S+) ", f.read())
    return [name for name in dict.fromkeys(steps) if name != "chdir"]


def missing_steps(lines):
    """The steps that have no "ok" line: a guest that skips one, or stops
    before it, must not count as clean."""
    done = {match.group(1) for match in
            (re.search(r"exfat: (\S+) ok$", line) for line in lines) if match}
    return [name for name in expected_steps() if name not in done]


def main():
    if len(sys.argv) != 3:
        print("usage: exfat-qemu-test.py IMAGE OUT")
        return 2
    image_src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "r5.image")
    card = os.path.join(out, "card.img")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    haiku = os.environ.get("HAIKU_TREE") or os.environ.get("HAIKU")
    if not haiku:
        print("set HAIKU_TREE to the Haiku tree")
        return 2
    bfs_path = (haiku + "/generated.x86_64/objects/linux/x86_64/release/"
                "tools/bfs_shell/bfs_shell")
    mkfs = os.environ.get("MKFS_EXFAT") or shutil.which("mkfs.exfat")
    fsck = os.environ.get("FSCK_EXFAT") or shutil.which("fsck.exfat")
    if not mkfs or not os.path.exists(mkfs):
        print("mkfs.exfat was not found; set MKFS_EXFAT")
        return 2
    if not fsck or not os.path.exists(fsck):
        print("fsck.exfat was not found; set FSCK_EXFAT")
        return 2
    print("copy", image_src)
    shutil.copy(image_src, image)
    subprocess.check_call(["dd", "if=/dev/zero", "of=" + card, "bs=1M",
                           "count=32", "status=none"])
    subprocess.check_call([mkfs, "-c", "32K", card])
    host = os.path.join(out, "exfat_host")
    src = os.path.join(ROOT, "distro/kernel/src/add-ons/kernel/file_systems/"
                       "exfat")
    subprocess.check_call([
        "g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-DEXFAT_HOST_TEST", "-I" + src, "-o", host,
        os.path.join(src, "exfat_update.cpp"),
        os.path.join(src, "exfat_host.cpp")])
    subprocess.check_call([host, card, "seed"])

    gcc = None
    tools = os.path.join(haiku, "generated.x86_64")
    direct = os.path.join(tools, "cross-tools-x86_64/bin/"
                          "x86_64-unknown-haiku-gcc")
    if os.path.exists(direct):
        gcc = direct
    elif os.path.isdir(tools):
        for name in os.listdir(tools):
            candidate = os.path.join(tools, name, "cross-tools-x86_64/bin/"
                                     "x86_64-unknown-haiku-gcc")
            if os.path.exists(candidate):
                gcc = candidate
                break
    if gcc is None:
        print("Haiku gcc was not found under", tools)
        return 2
    ops = os.path.join(out, "exfat-ops")
    subprocess.check_call([gcc, "-O2", "-o", ops,
                           os.path.join(ROOT, "scripts/exfat-guest.c")])
    print("guest binary", ops)

    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    guest = os.path.join(ROOT, "scripts/exfat-guest.sh")
    with open(guest, newline="") as f:
        text = f.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "exfat-guest"), "w", newline="\n") as f:
        f.write(text)
    job = ("job x-vnd.R5OS-exfat-test {\n"
           "\tlaunch /bin/sh /boot/home/users/user/exfat-guest\n"
           "\ton initial_volumes_mounted\n"
           "}\n")
    with open(os.path.join(stage, "exfat-job"), "w", newline="\n") as f:
        f.write(job)
    commands = ["mkdir myfs/system/settings/launch",
                "rm myfs/system/settings/launch/exfat-test",
                "cp :%s/exfat-job myfs/system/settings/launch/exfat-test" % stage,
                "rm myfs/home/users/user/exfat-guest",
                "cp :%s/exfat-guest myfs/home/users/user/exfat-guest" % stage,
                "rm myfs/home/users/user/exfat-ops",
                "cp :%s/exfat-ops myfs/home/users/user/exfat-ops" % out]
    planted = bfs(image, commands, bfs_path)
    if "Unmounting FS failed" in planted or "exfat-ops" not in bfs(
            image, ["ls myfs/home/users/user"], bfs_path):
        print(planted)
        print("FAIL bfs_shell did not write the image")
        return 1
    drive = os.environ.get("EXFAT_DRIVE", "ide")
    if drive not in ("ide", "virtio"):
        print("EXFAT_DRIVE must be ide or virtio")
        return 2
    if drive == "virtio":
        with open(os.path.join(stage, "exfat-unmount"), "w", newline="\n") as f:
            f.write("unmount\n")
        planted = bfs(image, [
            "rm myfs/home/users/user/exfat-unmount",
            "cp :%s/exfat-unmount myfs/home/users/user/exfat-unmount" % stage], bfs_path)
        if "Unmounting FS failed" in planted:
            print(planted)
            print("FAIL bfs_shell did not write the unmount marker")
            return 1
    print("planted", drive)

    if os.path.exists(serial):
        os.remove(serial)
    if os.path.exists(qmp_path):
        os.remove(qmp_path)
    drives = [
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image]
    if drive == "virtio":
        drives += ["-drive", "file=%s,format=raw,if=virtio" % card]
    else:
        drives += ["-drive",
                   "file=%s,format=raw,if=ide,index=1,media=disk" % card]
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-exfat",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none"] + drives + [
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    failed = False
    pulled = False
    unmounted = False
    try:
        time.sleep(1)
        call = qmp_key(qmp_path)
        seen = 0
        started = False
        next_enter = time.time() + 25
        pulled = False
        unmounted = not (drive == "virtio")
        deadline = time.time() + 420
        while time.time() < deadline:
            time.sleep(0.4)
            try:
                with open(serial, errors="replace") as f:
                    lines = [line.strip() for line in f
                             if "exfat:" in line and line.endswith("\n")]
            except OSError:
                lines = []
            if not started and time.time() >= next_enter:
                call("send-key", keys=[{"type": "qcode", "data": "ret"}])
                next_enter = time.time() + 15
            for line in lines[seen:]:
                seen += 1
                print(line)
                if "exfat: start" in line or line.startswith("exfat: fill"):
                    started = True
                    deadline = time.time() + 900
                if (" fail " in line or "mount 1" in line
                        or "mount-auto 1" in line):
                    failed = True
                if "exfat: pull" in line and "pull-close" not in line:
                    pulled = True
                    if drive != "virtio":
                        deadline = 0
                        break
                if drive == "virtio" and line.startswith("exfat: unmount"):
                    unmounted = line == "exfat: unmount 0"
                    if not unmounted:
                        failed = True
                    deadline = 0
                    break
        call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()
    if failed or not pulled or not unmounted:
        print("FAIL the guest did not finish cleanly")
        return 1
    with open(serial, errors="replace") as f:
        missing = missing_steps([line.strip() for line in f])
    if missing:
        print("FAIL no ok line for:", ", ".join(missing))
        return 1
    checked = subprocess.run([host, card, "pull"], capture_output=True,
                             text=True)
    print(checked.stdout)
    print(checked.stderr)
    if checked.returncode != 0:
        print("FAIL pull check", checked.returncode)
        return 1
    check = subprocess.run([fsck, "-n", card], capture_output=True, text=True)
    print(check.stdout)
    print(check.stderr)
    ok, note = check_fsck_output(check.returncode, check.stdout, check.stderr)
    print(note)
    if not ok:
        return 1
    print("exfat-qemu-test: clean")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
