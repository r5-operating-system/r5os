#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The installer's account checks in QEMU (#5047, PR #5303). Runs in WSL
on the raw image (r5-os.image), on private copies only; the guest side is
scripts/installer-account-guest.sh.

  1. install: a copy of IMAGE with Try R5 and the guest planted, and an
     empty 32 GiB disk. The guest starts the Installer with its test
     switch (R5_INSTALLER_TEST): erase that disk, administrator "tester"
     with a password this script makes up for the run and never prints.
     After "Install: done" the host reads the new disk with bfs_shell:
     the modes of system, system/settings and system/settings/etc must be
     the medium's (as the guest saw them before the install), the shadow
     file mode 600 and root's, no account without a password, and an
     Argon2id hash for tester.
  2. boot: the new disk alone, through UEFI (OVMF, q35). The guest checks
     the shadow again, the host presses Enter on an empty password (no
     desktop may start), then types the password (the desktop must start).
     Then the host reads that disk's syslog (OUT/boot-syslog.txt): the
     first boot transaction the Installer asked for ran, with its
     post-install scripts (#5395).
  3. stop: a fresh copy and disk; the guest says "stop" as soon as the
     copy has put the medium's passwd on the new disk (plus STOP_AFTER
     seconds) and it has run sync, while the copy runs, and the host stops QEMU at once (QMP
     quit, like a power cut). The whole install takes about 13 s with
     KVM, so the guest watches the target folder, not the clock. The host then reads
     the half-copied disk: shadow mode 600 and root's, no account without
     a password, the medium's administrator ("user") locked with "!", and
     no "tester" yet.

Usage: scripts/qemu-installer-account.py IMAGE OUT [install|stop|all]

  install runs parts 1 and 2, stop part 3, all (the default) all three.
  INSTALL_OVMF       OVMF code file (default /usr/share/OVMF/OVMF_CODE_4M.fd)
  INSTALL_STOP_AFTER extra seconds after passwd is copied (default 0)
  INSTALL_KEEP=1     keep the image copies and disks in OUT (they are
                     deleted otherwise; the medium copies held the
                     password file until the Installer removed it)

OUT gets notes.txt (every PASS and FAIL), the guest's serial logs, the
installer logs of the medium copies, and screenshots. Exit 0 only when
nothing failed.
"""

import json
import os
import re
import secrets
import shutil
import socket
import string
import struct
import subprocess
import sys
import time
import uuid

import r5_try_image

sys.stdout.reconfigure(line_buffering=True)

HAIKU = os.path.expanduser("~/r5os/haiku")
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "installer-account-guest.sh")
OVMF = os.environ.get("INSTALL_OVMF", "/usr/share/OVMF/OVMF_CODE_4M.fd")
STOP_AFTER = int(os.environ.get("INSTALL_STOP_AFTER", "0"))
DISK_BYTES = 32 * 1024 * 1024 * 1024
LOGIN = "tester"
NAME = "R5 Tester"
MEDIUM_ADMIN = "user"
TDIR = "myfs/system/settings/trtest-installer"
JOB = "myfs/system/settings/launch/trtest-installer"
FOLDERS = ["system", "system/settings", "system/settings/etc"]
# Haiku's BFS partition type, as the GPT stores it
BFS_TYPE = uuid.UUID("42465331-3ba3-10f1-802a-4861696b7521").bytes_le

notes = []


def note(line):
    print(line)
    notes.append(line)


def check(ok, text):
    note(("PASS " if ok else "FAIL ") + text)


def bfs(image, commands, offsets=()):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, *offsets, image], input=text,
                         capture_output=True, text=True, timeout=300)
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
        time.sleep(0.15)

    def type_secret(self, text):
        # Lower-case letters and digits are their own qcodes. Never
        # printed.
        for char in text:
            self.key(char)

    def dump(self, path):
        self.call("screendump", filename=path)
        time.sleep(0.5)
        try:
            from PIL import Image
            Image.open(path).save(path[:-4] + ".png")
            os.remove(path)
        except Exception as error:  # keep the PPM
            print("png:", error)


def plant(image, stage, password, stop_after):
    """The guest, its launch job, the login, the Installer's choices
    (mode 600) and Try R5 into the image copy."""
    os.makedirs(stage, exist_ok=True)
    with open(GUEST, newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    files = {
        "root.sh": guest,
        "login": LOGIN + "\n",
        "job": "job x-vnd.R5OS-trtest-installer {\n"
               "\tlaunch /bin/sh /boot/system/settings/trtest-installer/"
               "root.sh\n"
               "\ton initial_volumes_mounted\n"
               "}\n",
    }
    if stop_after is not None:
        files["stop-after"] = "%d\n" % stop_after
    for name, text in files.items():
        with open(os.path.join(stage, name), "w", newline="\n") as handle:
            handle.write(text)
    choices = os.path.join(stage, "choices")
    fd = os.open(choices, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", newline="\n") as handle:
        handle.write("disk-bytes=%d\nlogin=%s\nname=%s\npassword=%s\n"
                     % (DISK_BYTES, LOGIN, NAME, password))
    commands = ["mkdir " + TDIR, "mkdir myfs/system/settings/launch"]
    for name in list(files) + ["choices"]:
        if name == "job":
            continue
        target = TDIR + "/" + name
        commands += ["rm " + target, "cp :%s/%s %s" % (stage, name, target),
                     "chmod 644 " + target]
    commands += ["chmod 600 %s/choices" % TDIR,
                 "rm " + JOB, "cp :%s/job %s" % (stage, JOB),
                 "chmod 644 " + JOB]
    r5_try_image.plant(bfs, image, stage)
    out = bfs(image, commands)
    # The password stays only in the image copy, for the Installer.
    os.remove(choices)
    listing = bfs(image, ["ls " + TDIR])
    if "Unmounting FS failed" in out or not re.search(
            r"^-rw------- +0 +0 .* choices$", listing, re.M):
        print(listing)
        return False
    return True


def run_qemu(name, out, drives, password, uefi=False, minutes=60):
    """Boots, follows the guest's "trtest:" lines and returns the last
    one ("installed", "stop" or "done N"), or None on a timeout."""
    serial = os.path.join(out, name + "-serial.log")
    qmp_path = os.path.join(out, name + "-qmp.sock")
    for path in (serial, qmp_path):
        if os.path.exists(path):
            os.remove(path)
    machine = ["-machine", "pc,accel=kvm"]
    if uefi:
        vars_copy = os.path.join(out, name + "-vars.fd")
        shutil.copyfile(os.path.join(os.path.dirname(OVMF),
                                     "OVMF_VARS_4M.fd"), vars_copy)
        machine = ["-machine", "q35,accel=kvm",
                   "-drive", "if=pflash,format=raw,readonly=on,file=" + OVMF,
                   "-drive", "if=pflash,format=raw,file=" + vars_copy]
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-" + name, *machine,
        "-cpu", "host", "-m", "3072", "-smp", "2", "-display", "none",
        *drives,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-netdev", "user,id=net0,ipv4=on", "-device",
        "virtio-net-pci,netdev=net0",
        "-serial", "file:" + serial, "-qmp", "unix:%s,server,nowait"
        % qmp_path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    result = None
    try:
        time.sleep(1)
        qmp = Qmp(qmp_path)
        seen = 0
        deadline = time.time() + minutes * 60
        while time.time() < deadline and result is None:
            time.sleep(0.3)
            try:
                with open(serial, errors="replace") as handle:
                    lines = [l.strip() for l in handle
                             if "trtest:" in l and l.endswith("\n")]
            except OSError:
                lines = []
            for line in lines[seen:]:
                seen += 1
                words = line[line.index("trtest:") + 7:].split()
                if not words:
                    continue
                kind = words[0]
                if kind == "note":
                    note("%s: %s" % (name, " ".join(words[1:])))
                    continue
                print(name + ":", " ".join(words))
                if kind == "stop":
                    # At once, before anything else: the power cut.
                    qmp.call("quit")
                    result = "stop"
                    break
                if kind == "shot" and len(words) >= 2:
                    qmp.dump(os.path.join(out, "%s-%s.ppm"
                                          % (name, words[1])))
                elif kind == "key" and len(words) >= 2:
                    qmp.key(words[1])
                elif kind == "password":
                    qmp.type_secret(password)
                    qmp.key("ret")
                elif kind == "mode" and len(words) >= 6:
                    MODES.setdefault(words[1], {})[words[2]] = words[3:6]
                elif kind in ("installed", "done"):
                    result = " ".join(words)
                    break
        if result is None:
            check(False, "%s: the guest did not finish" % name)
            qmp.dump(os.path.join(out, name + "-last.ppm"))
        if result != "stop":
            qmp.call("quit")
    finally:
        try:
            qemu.wait(timeout=60)
        except subprocess.TimeoutExpired:
            qemu.kill()
    if os.path.exists(qmp_path):
        os.remove(qmp_path)
    return result


# What the guest saw: MODES[where][path] = [octal, uid, gid]
MODES = {}


def bfs_partition(disk):
    """bfs_shell's offsets of the R5 (BFS) partition of a GPT disk that
    the Installer made, or None."""
    with open(disk, "rb") as handle:
        handle.seek(512)
        header = handle.read(92)
        if header[:8] != b"EFI PART":
            return None
        entries, count, size = struct.unpack_from("<QII", header, 72)
        handle.seek(entries * 512)
        table = handle.read(count * size)
    for i in range(count):
        entry = table[i * size:(i + 1) * size]
        if entry[:16] == BFS_TYPE:
            first, last = struct.unpack_from("<QQ", entry, 32)
            return ["--start-offset", str(first * 512),
                    "--end-offset", str((last + 1) * 512)]
    return None


LS_LINE = re.compile(r"([-dlbcfi?])([-rwxs]{9}) +(\d+) +(\d+) +\d+ +\S+ +\S+ "
                     r"+(.+)$")


def ls_modes(disk, offsets, folder):
    """{name: [octal, uid, gid]} of the entries of folder ("" = root)."""
    found = {}
    for line in bfs(disk, ["ls myfs" + ("/" + folder if folder else "")],
                    offsets).splitlines():
        match = LS_LINE.search(line)
        if not match:
            continue
        bits = 0
        for i, char in enumerate(match.group(2)):
            if char != "-":
                bits |= 1 << (8 - i)
        found[match.group(5)] = ["%o" % bits, match.group(3), match.group(4)]
    return found


def shadow_fields(disk, offsets):
    """[(name, password field)] of the disk's shadow file; the fields stay
    in memory and are never printed."""
    text = bfs(disk, ["cat myfs/system/settings/etc/shadow"], offsets)
    fields = []
    for line in text.splitlines():
        line = line.split("fssh> ")[-1]
        # Only whole shadow lines (nine fields, the third a day number),
        # never bfs_shell's own messages.
        match = re.match(r"([a-z_][a-z0-9_.-]*):([^:]*):\d*:[^:]*:[^:]*:"
                         r"[^:]*:[^:]*:[^:]*:[^:]*$", line)
        if match:
            fields.append((match.group(1), match.group(2)))
    return fields


def check_disk(label, disk, after_stop):
    offsets = bfs_partition(disk)
    check(offsets is not None, "%s: the disk has a GPT with a BFS partition"
          % label)
    if offsets is None:
        return
    # Folder modes as the guest saw the medium's (check 3).
    for folder in FOLDERS:
        parent, _, leaf = folder.rpartition("/")
        got = ls_modes(disk, offsets, parent).get(leaf)
        want = MODES.get("medium", {}).get(folder)
        check(got is not None and got == want,
              "%s: %s is %s, the medium's is %s" % (label, folder, got, want))
    got = ls_modes(disk, offsets, "system/settings/etc").get("shadow")
    check(got is not None and got[0] == "600" and got[1] == "0",
          "%s: shadow is %s (mode, uid, gid), wanted 600 and root's"
          % (label, got))
    fields = shadow_fields(disk, offsets)
    names = [name for name, _ in fields]
    check(len(fields) > 0, "%s: shadow read, accounts %s"
          % (label, " ".join(names)))
    empty = [name for name, field in fields if field == ""]
    check(not empty, "%s: no account without a password (empty: %s)"
          % (label, " ".join(empty) or "none"))
    if after_stop:
        admin = [field for name, field in fields if name == MEDIUM_ADMIN]
        check(admin == ["!"], "%s: the medium's administrator \"%s\" is "
              "locked with \"!\"" % (label, MEDIUM_ADMIN))
        check(LOGIN not in names, "%s: no \"%s\" yet (the account step did "
              "not run)" % (label, LOGIN))
        etc = ls_modes(disk, offsets, "system/settings/etc")
        note("%s: passwd on the half-copied disk: %s"
             % (label, "yes" if "passwd" in etc else "no (lost with the "
                "unsynced journal; the shadow checks still hold)"))
    else:
        hashed = [field.startswith("$argon2id$") for name, field in fields
                  if name == LOGIN]
        check(hashed == [True], "%s: \"%s\" has an Argon2id hash"
              % (label, LOGIN))
    del fields


def save_installer_log(medium, out, name):
    text = bfs(medium, ["cat myfs/system/var/log/r5-installer.log"])
    with open(os.path.join(out, name + "-installer.log"), "w") as handle:
        handle.write(text)


def check_first_boot(disk, out):
    """#5395: the installed disk's first boot ran the Installer's first
    boot transaction (FirstBootProcessingNeeded): package_daemon started
    and finished it, and the post-install scripts ran."""
    offsets = bfs_partition(disk)
    if offsets is None:
        check(False, "first boot: the disk has a BFS partition")
        return
    text = ""
    for name in ("syslog.old", "syslog"):
        text += bfs(disk, ["cat myfs/system/var/log/" + name], offsets)
    with open(os.path.join(out, "boot-syslog.txt"), "w") as handle:
        handle.write(text)
    check("Requesting delayed first boot processing" in text,
          "first boot: package_daemon found FirstBootProcessingNeeded")
    check("Starting First Boot Processing" in text,
          "first boot: the first boot transaction was committed")
    check("first boot processing of \"/boot/system\" done" in text
          and "first boot processing of \"/boot/system\" failed" not in text,
          "first boot: package_daemon reports it done")
    finished = re.findall(r"script finished: (.+), package (\S+), result "
                          r"(-?\d+)", text)
    check(len(finished) > 0, "first boot: %d post-install scripts finished"
          % len(finished))
    for script, package, status in finished:
        if status != "0":
            note("note first boot: %s of %s ended with %s"
                 % (script, package, status))


def make_disk(path):
    with open(path, "wb") as handle:
        handle.truncate(DISK_BYTES)


def part(name, source, out, password, stop_after):
    medium = os.path.join(out, name + "-medium.image")
    disk = os.path.join(out, name + "-disk.img")
    print("copying", source)
    shutil.copyfile(source, medium)
    make_disk(disk)
    if not plant(medium, os.path.join(out, "stage-" + name), password,
                 stop_after):
        check(False, "%s: planting into the image copy" % name)
        return None, medium, disk
    print(name + ": planted")
    result = run_qemu(name, out, [
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % medium,
        "-drive", "file=%s,format=raw,if=virtio" % disk], password)
    save_installer_log(medium, out, name)
    return result, medium, disk


def main():
    args = sys.argv[1:]
    if len(args) not in (2, 3) or (len(args) == 3
                                    and args[2] not in ("install", "stop",
                                                        "all")):
        print(__doc__)
        return 2
    source, out = args[0], args[1]
    which = args[2] if len(args) == 3 else "all"
    os.makedirs(out, exist_ok=True)
    if not os.path.exists(BFS):
        print("FAIL no bfs_shell at", BFS)
        return 1
    if which != "stop" and not os.path.exists(OVMF):
        print("FAIL no OVMF at %s; set INSTALL_OVMF" % OVMF)
        return 1
    # Made up for this run, typed by the host, never printed or saved.
    password = "".join(secrets.choice(string.ascii_lowercase
                                      + string.digits) for _ in range(16))
    images = []

    if which in ("install", "all"):
        result, medium, disk = part("install", source, out, password, None)
        images += [medium, disk]
        check(result is not None and result.startswith("installed"),
              "install: the Installer finished (%s)" % result)
        if result is not None and result.startswith("installed"):
            check_disk("install", disk, False)
            result = run_qemu("boot", out, [
                "-drive", "file=%s,format=raw,if=virtio" % disk], password,
                uefi=True, minutes=20)
            check(result is not None and result.startswith("done"),
                  "boot: the installed disk ran the guest (%s)" % result)
            check_first_boot(disk, out)

    if which in ("stop", "all"):
        result, medium, disk = part("stop", source, out, password,
                                    STOP_AFTER)
        images += [medium, disk]
        check(result == "stop", "stop: stopped during the copy (%s)"
              % result)
        if result == "stop":
            check_disk("stop", disk, True)

    if os.environ.get("INSTALL_KEEP") != "1":
        for path in images:
            if os.path.exists(path):
                os.remove(path)
        for path in os.listdir(out):
            if path.endswith("-vars.fd"):
                os.remove(os.path.join(out, path))
    failed = sum(1 for line in notes if line.startswith("FAIL")
                 or ": FAIL " in line)
    with open(os.path.join(out, "notes.txt"), "w") as handle:
        handle.write("\n".join(notes) + "\n")
    print("done, %d failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
