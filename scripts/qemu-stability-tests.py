#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
"""One QEMU boot for the stability fixes (GitHub #3012, #3933, #3409).

Works on a private copy of the image and never stops another QEMU. Plants
the programs from scripts/build-stability-tests.sh, the radeon_hd settings
for Skia on Lavapipe under the compositor (gpu_draw, gpu_compositor_lavapipe)
and a UserBootscript that runs scripts/stability-guest.sh after Sign in.
Prints the guest's "stab:" lines and saves the screenshots it asks for.
Returns 1 when a line says FAIL, the kernel panics or stops in the debugger,
the session does not start, or a script whose last line is "stab: done" does
not get there; the sleep test also when one of its parts does not say "ok".

Usage: qemu-stability-tests.py IMAGE OUT TESTS [stress-seconds]

Optional, for another round of tests with the same harness:
  STAB_NVME   size in MiB of an empty emulated NVMe disk to attach
  STAB_GUEST  the guest script instead of scripts/stability-guest.sh
  STAB_FILES  the programs to plant from TESTS, space-separated
  STAB_ROOT   a script run as root by a launch job once the volumes are
              mounted (for calls that need root)
  STAB_SESSION   seconds from boot until the session is there, default 400;
                 then the kernel debugger says what the start waits for, in
                 OUT/kdl-no-session.log
  STAB_DEADLINE  seconds from boot before the run is stopped
  STAB_CPU    the QEMU -cpu value instead of "host", e.g.
              "host,+smap,+smep"
  STAB_OVMF   the OVMF code file (OVMF_CODE_4M.fd): start through UEFI on
              q35. IMAGE is then the anyboot image (r5-os-anyboot.iso); the
              files are planted in its BFS partition. OUT/vars.fd is a copy
              of STAB_OVMF_VARS (default: OVMF_VARS_4M.fd beside the code
              file), made once and kept, so a second run sees what the
              first one wrote; delete it for fresh variables.
  STAB_GPT    with STAB_OVMF: the EFI loader (haiku_loader.efi). IMAGE is
              then the raw image (r5-os.image); the files are planted in
              it, and the disk QEMU starts is OUT/gpt.img, an installed
              disk as the installer makes it: a GUID partition map, an EFI
              system partition (FAT32, 64 MiB, \\EFI\\BOOT\\BOOTX64.EFI) and
              IMAGE as the BFS partition. Needs sgdisk and mtools (mformat,
              mmd, mcopy) in WSL.
  STAB_SMP    the number of processors instead of 4
  STAB_DEVICES  more QEMU devices, separated by ";", e.g.
              "edu,dma_mask=0xffffffff"
  STAB_KERNEL  the lines of the kernel settings file, separated by ";",
              e.g. "iommu true", instead of the ones of the image
  STAB_DRIVERS  old-style drivers to plant from TESTS, separated by spaces.
              Each publishes itself in /dev/misc and loads when that folder
              is looked at.
  STAB_SLEEP  "1": the machine for the sleep test (docs/POWER.md, section
              6): q35 with only devices that can sleep (AHCI, NVMe, virtio
              and USB disks, e1000e and virtio network cards, HD Audio, xHCI
              with two USB hubs that have a disk, a network card, a sound card
              and a serial port behind them, the standard VGA), and sleep
              turned on in the image. When the guest
              says "sleep power off", QEMU is killed while the computer
              sleeps, and a new one starts with the same disks and the same
              OVMF variables. A reset does not do: QEMU keeps the CMOS
              shutdown byte of a sleep (0xfe) over a reset, and SeaBIOS then
              takes the way of a wake. The kernel log goes on in the same
              file. What HD Audio plays goes to OUT/sound.wav, and the
              host listens there when the guest says "sound starts",
              "sound plays" or "no sound" (SoundCheck). A program that enters
              the debugger is a failure, too.
              Use with STAB_ROOT=scripts/sleep-root.sh,
              STAB_GUEST=scripts/sleep-guest.sh and STAB_FILES="". TESTS
              has the driver r5_sleep_test and multicast_ping_test, from
              scripts/build-stability-tests.sh; they go into the image, too.
              "auto": the same machine for a computer that goes to sleep by
              itself, with STAB_ROOT and STAB_GUEST both
              scripts/sleep-auto-guest.sh; its first lines say which two
              boots there are. The power settings are then 5 minutes for the
              sleep, 1 for the display, and Sleep for the power button. When
              the guest says "sleep then wake" the host wakes the next sleep,
              and "press power" presses the power button. Any other sleep is
              a failure.
              "devices": the same machine, with a second AHCI disk, and with
              the NVMe disk, the USB controller and the e1000e each behind a
              port of PCI Express; scripts/test-sleep-devices.sh sets the
              rest.
  STAB_SLEEP_SETTINGS  with STAB_SLEEP: more lines for the settings of the
              sleep, separated by ";", e.g. "acpi_nvs true". With "s0ix
              test" the computer uses S0ix instead of S3 for the whole test.
              QEMU does not offer that, so it gets the made-up firmware
              device of scripts/sleep-host/lps0.asl (needs iasl), whose calls
              go to OUT/lps0.txt, and a port to plug a device in
"""

import array
import json
import operator
import os
import random
import re
import shutil
import socket
import subprocess
import sys
import time
import wave
import r5_try_image
from r5_kdl import kdl_dump

sys.stdout.reconfigure(line_buffering=True)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BFS = (os.path.expanduser("~/r5os/haiku/generated.x86_64/objects/linux/x86_64/"
       "release/tools/bfs_shell/bfs_shell"))
W, H = 1280, 800


# bfs_shell's offsets of the BFS partition in an anyboot image (STAB_OVMF)
BFS_OFFSETS = []


def bfs(image, commands):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS] + BFS_OFFSETS + [image], input=text,
                         capture_output=True, text=True, timeout=180)
    return run.stdout + run.stderr


def make_gpt_disk(image, loader, disk, recovery=None):
    """An installed disk (STAB_GPT): GPT, a 64 MiB EFI system partition
    with the loader as EFI/BOOT/BOOTX64.EFI, and "image" (raw BFS) as the
    BFS partition. With "recovery" (a raw BFS image with the recovery
    marker, x1-channel.py plant-recovery; 13 Dec 2026) a third partition of
    the R5 recovery type (R5RecoveryPartition.h) holds it. Returns the
    disk's path."""
    mib = 1024 * 1024
    esp_start, esp_size = mib, 64 * mib
    bfs_start = esp_start + esp_size
    bfs_size = (os.path.getsize(image) + mib - 1) // mib * mib
    rec_start = bfs_start + bfs_size
    rec_size = 0
    if recovery is not None:
        rec_size = (os.path.getsize(recovery) + mib - 1) // mib * mib
    with open(disk, "wb") as handle:
        # the backup GPT needs the last MiB
        handle.truncate(rec_start + rec_size + mib)
    partitions = [
        "-n", "1:%d:%d" % (esp_start // 512, (bfs_start // 512) - 1),
        "-t", "1:EF00", "-c", "1:EFI",
        "-n", "2:%d:%d" % (bfs_start // 512, (bfs_start + bfs_size) // 512 - 1),
        # Haiku BFS
        "-t", "2:42465331-3BA3-10F1-802A-4861696B7521", "-c", "2:R5"]
    if recovery is not None:
        partitions += [
            "-n", "3:%d:%d" % (rec_start // 512,
                (rec_start + rec_size) // 512 - 1),
            # R5 recovery
            "-t", "3:4C7718A1-CCBB-4D23-844E-96B814CDDDDA",
            "-c", "3:R5 Recovery"]
    subprocess.run(["sgdisk", "--clear"] + partitions + [disk], check=True,
                   capture_output=True)
    # The FAT is made in a file of the partition's own size: mformat with
    # "disk@@offset" takes its size from the rest of the disk, and Haiku's
    # FAT then refuses the partition ("sectors past end of vol", update
    # service QEMU run, 11 Dec 2026).
    esp = disk + ".esp"
    with open(esp, "wb") as handle:
        handle.truncate(esp_size)
    try:
        subprocess.run(["mformat", "-i", esp, "-F", "-v", "EFI", "::"],
                       check=True, capture_output=True)
        subprocess.run(["mmd", "-i", esp, "::/EFI", "::/EFI/BOOT"],
                       check=True, capture_output=True)
        subprocess.run(["mcopy", "-i", esp, loader,
                        "::/EFI/BOOT/BOOTX64.EFI"], check=True,
                       capture_output=True)
        with open(esp, "rb") as source, open(disk, "r+b") as target:
            target.seek(esp_start)
            shutil.copyfileobj(source, target, 16 * mib)
    finally:
        os.remove(esp)
    with open(image, "rb") as source, open(disk, "r+b") as target:
        target.seek(bfs_start)
        shutil.copyfileobj(source, target, 16 * mib)
    if recovery is not None:
        with open(recovery, "rb") as source, open(disk, "r+b") as target:
            target.seek(rec_start)
            shutil.copyfileobj(source, target, 16 * mib)
    return disk


def anyboot_bfs_offsets(image):
    """The BFS partition (MBR type 0xeb, src/tools/anyboot) as bfs_shell
    --start-offset and --end-offset."""
    with open(image, "rb") as handle:
        mbr = handle.read(512)
    if mbr[510:512] != b"\x55\xaa":
        raise SystemExit("FAIL %s has no MBR (not an anyboot image)" % image)
    for index in range(4):
        entry = mbr[446 + 16 * index:462 + 16 * index]
        if entry[4] == 0xeb:
            start = int.from_bytes(entry[8:12], "little") * 512
            size = int.from_bytes(entry[12:16], "little") * 512
            return ["--start-offset", str(start),
                    "--end-offset", str(start + size)]
    raise SystemExit("FAIL no BFS partition in %s" % image)


class Qmp:
    def __init__(self, path):
        for _ in range(200):
            try:
                self.sock = socket.socket(socket.AF_UNIX)
                self.sock.connect(path)
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise SystemExit("FAIL qmp")
        self.file = self.sock.makefile("rw")
        self.file.readline()
        self.call("qmp_capabilities")

    def call(self, command, **arguments):
        self.file.write(json.dumps({"execute": command,
                                    "arguments": arguments}) + "\n")
        self.file.flush()
        while True:
            reply = json.loads(self.file.readline())
            if "return" in reply or "error" in reply:
                return reply

    def click(self, x, y):
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / H)}}])
        time.sleep(0.3)
        for down in (True, False):
            self.call("input-send-event", events=[
                {"type": "btn", "data": {"down": down, "button": "left"}}])
            time.sleep(0.12)

    def key(self, name):
        self.call("send-key", keys=[{"type": "qcode", "data": name}])

    def move(self, x, y):
        self.call("input-send-event", events=[
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / H)}}])

    def drag(self, x1, y1, x2, y2, steps=12):
        # left button down at (x1, y1), move in steps to (x2, y2), release
        self.move(x1, y1)
        time.sleep(0.2)
        self.call("input-send-event", events=[
            {"type": "btn", "data": {"down": True, "button": "left"}}])
        for step in range(1, steps + 1):
            time.sleep(0.05)
            self.move(x1 + (x2 - x1) * step / steps,
                      y1 + (y2 - y1) * step / steps)
        time.sleep(0.1)
        self.call("input-send-event", events=[
            {"type": "btn", "data": {"down": False, "button": "left"}}])

    def shot(self, path):
        self.call("screendump", filename=path)
        time.sleep(0.5)
        try:
            from PIL import Image
            Image.open(path).save(path[:-4] + ".png")
            os.remove(path)
        except Exception as error:
            print("png:", error)


def make_noise(path, seconds=30, rate=48000):
    """The sound of the sleep test. Noise, because it is played twice at the
    same time, and two equal tones can cancel each other out."""
    values = array.array("h", random.Random(5).randbytes(seconds * rate * 4))
    if sys.byteorder == "big":
        values.byteswap()
    with wave.open(path, "wb") as handle:
        handle.setparams((2, 2, rate, 0, "NONE", ""))
        handle.writeframes(values.tobytes())


class SoundCheck:
    """Listens to what QEMU writes to a WAV file ("-audiodev wav", 16 bit,
    stereo). The file only grows while the sound card's stream runs. So this
    sees a stream that stands still, one that plays silence, and one that only
    repeats its last buffers, because the media server no longer fills them."""

    HEADER = 44     # QEMU fills in the sizes at the end, so no wave module
    LIMIT = 5       # seconds; sleep-root.sh waits longer than that
    FIRST_LIMIT = 20    # for the first sound, which starts slowly
    LOUD = 300      # of 32767

    def __init__(self, path, what, silent, limit=LIMIT):
        self.path = path
        self.what = what
        self.silent = silent
        self.start = self.size()
        self.until = time.time() + limit

    def size(self):
        size = os.path.getsize(self.path) if os.path.exists(self.path) else 0
        return max(0, size - self.HEADER) // 4 * 4

    def peak(self, start, end):
        if end <= start:
            return 0
        with open(self.path, "rb") as handle:
            handle.seek(self.HEADER + start)
            data = handle.read(end - start)
        values = array.array("h", data[:len(data) // 4 * 4])
        if sys.byteorder == "big":
            values.byteswap()
        return max(max(values), -min(values)) if values else 0

    def repeats(self, end, rate):
        """Whether the noise before end was also played less than 0.8 s
        earlier. New noise looks like none of that."""
        count = 400
        with open(self.path, "rb") as handle:
            handle.seek(self.HEADER + max(0, end - rate * 4))
            data = handle.read(min(end, rate * 4))
        values = array.array("h", data[:len(data) // 4 * 4])
        if sys.byteorder == "big":
            values.byteswap()
        left = values[::2]
        last = left[-count:]
        own = sum(map(operator.mul, last, last))
        # The sound card has another rate than the file, so the two are never
        # quite equal.
        for back in range(200, min(rate * 4 // 5, len(left) - count)):
            start = len(left) - count - back
            before = left[start:start + count]
            both = sum(map(operator.mul, last, before))
            if both > 0 and both * both > 0.36 * own * sum(
                    map(operator.mul, before, before)):
                return True
        return False

    def result(self):
        """None while it listens, then the line to print."""
        size = self.size()
        rate = 0
        if size > 0:
            with open(self.path, "rb") as handle:
                handle.seek(24)
                rate = int.from_bytes(handle.read(4), "little")
        played = (size - self.start) / 4 / rate if rate > 0 else 0
        if self.silent:
            if time.time() < self.until:
                return None
            peak = self.peak(self.start, size)
            return "host: %s %s: %.1f s of the stream, peak %d" % (
                "FAIL sound" if peak >= self.LOUD else "no sound", self.what,
                played, peak)
        # A second of it, and the last half of that is not silent.
        peak = self.peak(max(self.start, size - rate * 2), size)
        if played >= 1 and peak >= self.LOUD:
            if self.repeats(size, rate):
                return "host: FAIL the last sound repeats %s" % self.what
            return "host: sound plays %s: %.1f s, peak %d" % (
                self.what, played, peak)
        if time.time() < self.until:
            return None
        return "host: FAIL no sound %s: %.1f s of the stream, peak %d" % (
            self.what, played, peak)


def is_suspended(qmp):
    state = qmp.call("query-status").get("return", {})
    return state.get("status") == "suspended"


# What the firmware has to hear at each sleep in S0ix and at the wake after it:
# the letters of scripts/sleep-host/lps0.asl. The "b" is the question which
# devices have to sleep.
LPS0_ENTER = "bdDHFf"
LPS0_LEAVE = "gGIEe"


def check_lps0(path, least, end):
    """The number of failures: every sleep has to make the same calls. "end" is
    what is left over: a sleep the power is taken from has no wake."""
    with open(path) as handle:
        calls = handle.read()
    whole = LPS0_ENTER + LPS0_LEAVE
    count = calls.count(whole)
    rest = calls.replace(whole, "")
    print("host: the firmware heard of %d sleeps and wakes, and also \"%s\"" % (
        count, rest))
    if count < least or rest != end:
        print("host: FAIL the calls of the firmware are not as expected")
        return 1
    return 0


def start_qemu(command, qmp_path, errors):
    # A QEMU that was killed leaves its socket behind.
    if os.path.exists(qmp_path):
        os.remove(qmp_path)
    with open(errors, "a") as handle:
        return subprocess.Popen(command, stdout=subprocess.DEVNULL,
                                stderr=handle)


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    source, out, tests = sys.argv[1:4]
    seconds = sys.argv[4] if len(sys.argv) > 4 else "600"
    os.makedirs(out, exist_ok=True)
    image = os.path.join(out, "stab.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(out, "qmp.sock")
    qemu_errors = os.path.join(out, "qemu.err")
    sound = os.path.join(out, "sound.wav")
    for name in (serial, qmp_path, qemu_errors, sound):
        if os.path.exists(name):
            os.remove(name)
    shutil.copyfile(source, image)
    firmware = []
    machine = "pc,accel=kvm"
    if os.environ.get("STAB_OVMF"):
        code = os.environ["STAB_OVMF"]
        template = os.environ.get("STAB_OVMF_VARS", os.path.join(
            os.path.dirname(code), "OVMF_VARS_4M.fd"))
        vars_copy = os.path.join(out, "vars.fd")
        if not os.path.exists(vars_copy):
            shutil.copyfile(template, vars_copy)
        firmware = [
            "-drive", "if=pflash,format=raw,readonly=on,file=" + code,
            "-drive", "if=pflash,format=raw,file=" + vars_copy]
        machine = "q35,accel=kvm"
        if not os.environ.get("STAB_GPT"):
            BFS_OFFSETS[:] = anyboot_bfs_offsets(image)

    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    guest_path = os.environ.get("STAB_GUEST", "scripts/stability-guest.sh")
    files = os.environ.get(
        "STAB_FILES", "tls_dtor_test libtlsdtor.so tls_leak_test "
        "libtlsleak_a.so libtlsleak_b.so libtlsleak_big.so window_stress").split()
    with open(os.path.join(ROOT, guest_path), newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "stabtest"), "w", newline="\n") as handle:
        handle.write(guest)
    # Only a script that always says so: others end in another way, or say it
    # in one of their modes.
    says_done = re.compile(
        r'^(say "?done"?|echo "stab: done"[^|;]*)$', re.MULTILINE)
    must_end = says_done.search(guest) is not None
    with open(os.path.join(stage, "UserBootscript"), "w",
              newline="\n") as handle:
        handle.write("#!/bin/sh\n/bin/sh /boot/home/users/user/stabtest %s "
                     "> /boot/home/users/user/stabtest.txt 2>&1 &\n" % seconds)
    with open(os.path.join(stage, "radeon_hd"), "w", newline="\n") as handle:
        # STAB_RADEON replaces the settings, e.g. "gpu_draw false" (Painter)
        handle.write(os.environ.get(
            "STAB_RADEON", "gpu_draw true;gpu_compositor_lavapipe true")
            .replace(";", "\n") + "\n")
    sleep_auto = os.environ.get("STAB_SLEEP") == "auto"
    sleep_devices = os.environ.get("STAB_SLEEP") == "devices"
    sleep_test = (os.environ.get("STAB_SLEEP") == "1" or sleep_auto
                  or sleep_devices)
    sleep_lines = [line.split() for line in
                   os.environ.get("STAB_SLEEP_SETTINGS", "").split(";")]
    if sleep_test:
        machine = "q35,accel=kvm"
    settings = "myfs/home/users/user/config/settings"
    # bfs_shell's cp does not replace a file, so each target is removed first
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
        "mkdir myfs/home/users/user/stabtests"]
    if sleep_test:
        with open(os.path.join(stage, "sleep"), "w", newline="\n") as handle:
            handle.write("s3 true\n" + "".join(
                line.strip() + "\n" for line in os.environ.get(
                    "STAB_SLEEP_SETTINGS", "").split(";") if line.strip()))
        driver = os.path.join(tests, "r5_sleep_test")
        files.append("multicast_ping_test")
        for path in (driver, os.path.join(tests, files[-1])):
            if not os.path.exists(path):
                print("FAIL no %s; run scripts/build-stability-tests.sh" % path)
                return 1
        folder = "myfs/system/non-packaged"
        for name in ("", "/add-ons", "/kernel", "/drivers", "/misc"):
            folder += name
            commands.append("mkdir " + folder)
        commands += [
            "rm myfs/system/settings/kernel/drivers/sleep",
            "cp :%s/sleep myfs/system/settings/kernel/drivers/sleep" % stage,
            "rm %s/r5_sleep_test" % folder,
            "cp :%s %s/r5_sleep_test" % (driver, folder),
            "chmod 755 %s/r5_sleep_test" % folder]
        with open(os.path.join(stage, "power"), "w", newline="\n") as handle:
            # Behind the lock screen no hold for the display counts, and the
            # programs of these tests are those of the person on screen.
            handle.write("password_after_sleep false\n")
            if sleep_auto:
                handle.write("sleep_on_ac 5\nsleep_on_battery 5\n"
                             "display_off_on_ac 1\n"
                             "display_off_on_battery 1\n"
                             "power_button sleep\n")
        commands += ["rm myfs/system/settings/power",
                     "cp :%s/power myfs/system/settings/power" % stage]
        make_noise(os.path.join(stage, "noise.wav"), 8 if sleep_auto else 30)
        noise = "myfs/home/users/user/noise.wav"
        commands += ["rm " + noise, "cp :%s/noise.wav %s" % (stage, noise),
                     "chmod 644 " + noise]
    if os.environ.get("STAB_KERNEL"):
        with open(os.path.join(stage, "kernel"), "w", newline="\n") as handle:
            handle.write(os.environ["STAB_KERNEL"].replace(";", "\n") + "\n")
        kernel = "myfs/system/settings/kernel/drivers/kernel"
        commands += ["rm " + kernel, "cp :%s/kernel %s" % (stage, kernel)]
    drivers = os.environ.get("STAB_DRIVERS", "").split()
    folder = "myfs/system/non-packaged"
    for name in ("", "/add-ons", "/kernel", "/drivers", "/dev", "/misc"):
        folder += name
        if drivers:
            commands.append("mkdir " + folder)
    for name in drivers:
        commands += ["rm %s/%s" % (folder, name),
                     "cp :%s/%s %s/%s" % (tests, name, folder, name),
                     "chmod 755 %s/%s" % (folder, name)]
    if os.environ.get("STAB_DISK2"):
        # mounting needs root: a system launch job mounts the second disk
        with open(os.path.join(stage, "disk2"), "w", newline="\n") as handle:
            handle.write(
                "#!/bin/sh\n"
                "say() { echo \"stab: $*\" > /dev/dprintf 2> /dev/null; }\n"
                "mkdir -p /tmp/disk2\n"
                "out=$(mount -t bfs /dev/disk/ata/0/slave/raw /tmp/disk2 2>&1)\n"
                "say \"disk2 mount exit=$? $out\"\n"
                "say \"disk2 ls: $(ls /tmp/disk2 2>&1 | head -3 | tr '\\n' ' ')\"\n"
                "unmount /tmp/disk2 > /dev/null 2>&1\n")
        with open(os.path.join(stage, "disk2-job"), "w", newline="\n") as handle:
            handle.write("job x-vnd.R5OS-stab-disk2 {\n"
                         "\tlaunch /bin/sh /boot/home/users/user/stabdisk2\n"
                         "\ton initial_volumes_mounted\n"
                         "}\n")
        commands += [
            "mkdir myfs/system/settings/launch",
            "rm myfs/system/settings/launch/stab-disk2",
            "cp :%s/disk2-job myfs/system/settings/launch/stab-disk2" % stage,
            "rm myfs/home/users/user/stabdisk2",
            "cp :%s/disk2 myfs/home/users/user/stabdisk2" % stage]
    if os.environ.get("STAB_ROOT"):
        with open(os.path.join(ROOT, os.environ["STAB_ROOT"]),
                  newline="") as handle:
            root_script = handle.read().replace("\r\n", "\n")
        with open(os.path.join(stage, "stabroot"), "w", newline="\n") as handle:
            handle.write(root_script)
        must_end = must_end or says_done.search(root_script) is not None
        with open(os.path.join(stage, "root-job"), "w", newline="\n") as handle:
            handle.write("job x-vnd.R5OS-stab-root {\n"
                         "\tlaunch /bin/sh /boot/home/users/user/stabroot\n"
                         "\ton initial_volumes_mounted\n"
                         "}\n")
        commands += [
            "mkdir myfs/system/settings/launch",
            "rm myfs/system/settings/launch/stab-root",
            "cp :%s/root-job myfs/system/settings/launch/stab-root" % stage,
            "rm myfs/home/users/user/stabroot",
            "cp :%s/stabroot myfs/home/users/user/stabroot" % stage]
    for name in files:
        commands += ["rm myfs/home/users/user/stabtests/%s" % name,
                     "cp :%s/%s myfs/home/users/user/stabtests/%s" % (tests, name, name),
                     "chmod 755 myfs/home/users/user/stabtests/%s" % name]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text or (files and files[-1] not in bfs(
            image, ["ls myfs/home/users/user/stabtests"])) or (
            drivers and drivers[-1] not in bfs(image, ["ls " + folder])):
        print(text)
        print("FAIL bfs_shell did not plant the tests")
        return 1
    print("planted, stress", seconds, "s")

    # STAB_DISK2: a second IDE disk (a copy), e.g. a corrupt BFS image that
    # stability-guest.sh mounts (GitHub #1719)
    disk = image
    if os.environ.get("STAB_OVMF") and os.environ.get("STAB_GPT"):
        # the planted raw image becomes the BFS partition of an installed
        # GPT disk
        disk = make_gpt_disk(image, os.environ["STAB_GPT"],
                             os.path.join(out, "gpt.img"))
        print("GPT disk", disk)
    drives = ["-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % disk]
    if os.environ.get("STAB_DISK2"):
        disk2 = os.path.join(out, "disk2.img")
        shutil.copyfile(os.environ["STAB_DISK2"], disk2)
        drives += ["-drive",
                   "file=%s,format=raw,if=ide,index=1,media=disk" % disk2]
    if os.environ.get("STAB_NVME"):
        # STAB_NVME=<MiB>: an empty emulated NVMe disk for I/O load tests
        nvme = os.path.join(out, "nvme.img")
        with open(nvme, "wb") as handle:
            handle.truncate(int(os.environ["STAB_NVME"]) * 1024 * 1024)
        drives += ["-drive", "file=%s,format=raw,if=none,id=nvm0" % nvme,
                   "-device", "nvme,serial=r5nvme0,drive=nvm0"]
    devices = [
        "-usb", "-device", "usb-tablet",
        "-object", "rng-random,id=rng0,filename=/dev/urandom",
        "-device", "virtio-rng-pci,rng=rng0",
        "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0"]
    if sleep_test:
        for name in ("nvme", "virtio", "usb", "usbhub"):
            with open(os.path.join(out, name + ".img"), "wb") as handle:
                handle.truncate(64 * 1024 * 1024)
            drives += ["-drive", "file=%s,format=raw,if=none,id=%s-disk" % (
                os.path.join(out, name + ".img"), name)]
        devices = [
            "-global", "ICH9-LPC.disable_s3=0",
            "-device", "nvme,serial=r5nvme0,drive=nvme-disk",
            "-device", "virtio-blk-pci,drive=virtio-disk",
            "-device", "qemu-xhci,id=xhci",
            "-device", "usb-tablet,bus=xhci.0,port=1",
            "-device", "usb-storage,bus=xhci.0,port=2,drive=usb-disk",
            # a hub in a hub, with a disk that has to stay the same one, and
            # devices that are found anew after the wake
            "-device", "usb-hub,bus=xhci.0,port=3",
            "-device", "usb-hub,bus=xhci.0,port=3.1",
            "-device", "usb-storage,bus=xhci.0,port=3.1.1,drive=usbhub-disk,"
            "serial=r5hub0",
            "-netdev", "user,id=net2,net=10.0.4.0/24",
            "-device", "usb-net,bus=xhci.0,port=3.2,netdev=net2",
            "-audiodev", "none,id=audio0",
            "-device", "usb-audio,bus=xhci.0,port=3.3,audiodev=audio0",
            "-chardev", "null,id=usbserial0",
            "-device", "usb-serial,bus=xhci.0,port=3.4,chardev=usbserial0",
            # the media server plays on this one, not on the USB card
            "-audiodev", "wav,id=audio1,path=" + sound,
            "-device", "ich9-intel-hda",
            "-device", "hda-duplex,audiodev=audio1",
            "-netdev", "user,id=net0", "-device", "e1000e,netdev=net0",
            "-netdev", "user,id=net1,net=10.0.3.0/24",
            "-device", "virtio-net-pci,netdev=net1"]
    for device in filter(None, os.environ.get("STAB_DEVICES", "").split(";")):
        # an IOMMU has to come before the devices behind it
        devices = ["-device", device] + devices
    if sleep_devices:
        ports = []
        for number, start in enumerate(("nvme,", "qemu-xhci,", "e1000e,"), 1):
            index = next(i for i, text in enumerate(devices)
                         if text.startswith(start))
            devices[index] += ",bus=port%d" % number
            ports += ["-device", "pcie-root-port,id=port%d,chassis=%d"
                      % (number, number)]
        devices = ports + devices
        ahci = os.path.join(out, "ahci.img")
        with open(ahci, "wb") as handle:
            handle.write(b"R5-AHCI-DISK")  # sleep-devices-root.sh looks for it
            handle.truncate(64 * 1024 * 1024)
        drives += ["-drive", "file=%s,format=raw,if=none,id=ahci-disk" % ahci,
                   "-device", "ide-hd,bus=ide.2,drive=ahci-disk"]
    s0ix = sleep_test and ["s0ix", "test"] in sleep_lines
    lps0_calls = os.path.join(out, "lps0.txt")
    if s0ix:
        table = os.path.join(out, "lps0")
        if os.path.exists(lps0_calls):
            os.remove(lps0_calls)
        subprocess.run(["iasl", "-p", table, os.path.join(
            ROOT, "scripts", "sleep-host", "lps0.asl")], check=True,
            stdout=subprocess.DEVNULL)
        devices += [
            "-acpitable", "file=%s.aml" % table,
            "-chardev", "file,id=lps0,append=on,path=" + lps0_calls,
            "-device", "isa-debugcon,iobase=0xe9,chardev=lps0",
            "-device", "pcie-root-port,id=hot,chassis=9"]
    command = [
        "qemu-system-x86_64", "-name", "R5-stab",
        "-machine", machine, "-cpu", os.environ.get("STAB_CPU", "host"), "-m", "4096",
        "-smp", os.environ.get("STAB_SMP", "4"),
        "-display", "none"] + firmware + drives + devices + [
        "-vga", "std",
        "-chardev", "file,id=serial0,append=on,path=" + serial,
        "-serial", "chardev:serial0",
        "-qmp", "unix:%s,server,nowait" % qmp_path]
    qemu = start_qemu(command, qmp_path, qemu_errors)
    try:
        qmp = Qmp(qmp_path)
        boot = time.time()
        started = False
        # Enter takes the welcome screen's default (Try R5, Next) and then
        # Sign in without a password, like the other QEMU tests; fixed
        # click positions broke when the welcome screen changed.
        next_enter = boot + 30
        seen = 0
        suspended_since = None
        power_off_by = None
        failures = 0
        done = False
        sound_check = None
        # The parts of scripts/sleep-root.sh. The host counts them itself: the
        # script starts each part without the failures of the one before.
        missing = {"stab: sleep part %d ok" % part
                   for part in range(6 if s0ix else 5)}
        # In S0ix QEMU runs on: only the kernel log says that it sleeps.
        resting = False
        when_asleep = None
        if sleep_auto:
            missing = {"stab: sleep auto %s ok" % part for part in (
                ("timer", "sound", "button")
                if ["automatic", "true"] in sleep_lines else ("off", "hold"))}
        elif sleep_devices:
            missing = {"stab: sleep devices %s ok" % part
                       for part in ("rounds", "stopped")}
        elif not sleep_test:
            missing = set()
        session_limit = int(os.environ.get("STAB_SESSION", "400"))
        # STAB_DEADLINE: seconds from boot for a guest script that runs
        # longer than the stress time plus 15 minutes
        deadline = time.time() + int(
            os.environ.get("STAB_DEADLINE", int(seconds) + 900))
        while time.time() < deadline and qemu.poll() is None:
            time.sleep(0.5)
            if sleep_test:
                if not (resting or is_suspended(qmp)):
                    suspended_since = None
                elif suspended_since is None:
                    suspended_since = time.time()
                elif power_off_by is not None:
                    print("host: the power goes while it sleeps")
                    qemu.kill()
                    qemu.wait()
                    qemu = start_qemu(command, qmp_path, qemu_errors)
                    qmp = Qmp(qmp_path)
                    power_off_by = None
                    suspended_since = None
                    resting = False
                    # the welcome screen and Sign in once more
                    started = False
                    boot = time.time()
                    next_enter = boot + 30
                elif (when_asleep is not None
                        and time.time() - suspended_since > 3):
                    print("host: it sleeps: " + when_asleep)
                    if when_asleep == "wake":
                        # no input: that would start the time without use again
                        qmp.call("system_powerdown" if resting
                                 else "system_wakeup")
                    elif when_asleep == "press power":
                        qmp.call("system_powerdown")
                    elif when_asleep == "press key":
                        qmp.key("shift")
                    else:
                        qmp.call("input-send-event", events=[
                            {"type": "rel", "data": {"axis": "x",
                                                     "value": 5}}])
                        # ACPI tells the computer about that
                        reply = qmp.call("device_add", driver="pci-testdev",
                                         id="plugged", bus="hot")
                        if "error" in reply:
                            print("host: FAIL device_add: %s" % reply["error"])
                            failures += 1
                    when_asleep = None
                    suspended_since = time.time()
                elif sleep_auto and time.time() - suspended_since > 10:
                    print("host: FAIL a sleep that was not expected, or no "
                          "wake after it")
                    failures += 1
                    qmp.call("system_powerdown" if resting
                             else "system_wakeup")
                    suspended_since = time.time()
                elif time.time() - suspended_since > 30:
                    print("host: FAIL the clock did not wake it, waking it")
                    failures += 1
                    qmp.call("system_powerdown" if resting
                             else "system_wakeup")
                    suspended_since = None
                if power_off_by is not None and time.time() > power_off_by:
                    print("host: FAIL it did not sleep, the power stays on")
                    failures += 1
                    power_off_by = None
            if sound_check is not None:
                heard = sound_check.result()
                if heard is not None:
                    print(heard)
                    if "FAIL" in heard:
                        failures += 1
                    sound_check = None
            if not started:
                # A key wakes a computer that sleeps, in QEMU too: the round
                # is then shorter than the clock was set for.
                if time.time() >= next_enter and not is_suspended(qmp):
                    qmp.key("ret")
                    next_enter = time.time() + 15
                if time.time() - boot > session_limit:
                    qmp.shot(os.path.join(out, "no-session.ppm"))
                    print("FAIL no session after %d s" % session_limit)
                    # what the programs of a start wait for (issue 5986)
                    print(kdl_dump(qmp.call, serial, out, "no-session", (
                        "app_server", "launch_daemon", "registrar", "Login",
                        "FirstBootPrompt")))
                    return 1
            try:
                with open(serial, errors="replace") as handle:
                    # Each line counts once: one that is still being written
                    # waits for the next look.
                    lines = [line.strip() for line in handle
                             if line.endswith("\n")
                             and ("stab:" in line or "PANIC" in line
                                  or (sleep_test and "sleep: " in line)
                                  or (sleep_test
                                      and "entered the debugger" in line)
                                  or "KERN: debugger" in line)]
            except OSError:
                lines = []
            for line in lines[seen:]:
                seen += 1
                print(line)
                if ("PANIC" in line or "KERN: debugger" in line
                        or "entered the debugger" in line
                        or ("stab:" in line and "FAIL" in line)):
                    failures += 1
                missing = {part for part in missing if part not in line}
                if re.search(r"sleep: S0ix: \d+ processors rest", line):
                    resting = True
                elif "sleep: S0ix: rested" in line:
                    resting = False
                if (s0ix or sleep_auto) and "stab: sleep then " in line:
                    when_asleep = line.split("stab: sleep then ")[1]
                    if when_asleep == "nothing":
                        when_asleep = None
                if line.endswith("stab: press power"):
                    qmp.call("system_powerdown")
                if "stab: start" in line:
                    started = True
                if "stab: drag " in line:
                    x1, y1, x2, y2 = (int(v) for v in line.split()[-4:])
                    qmp.drag(x1, y1, x2, y2)
                if line.endswith("stab: sleep power off"):
                    power_off_by = time.time() + 60
                heard = re.search(
                    "stab: (sound plays|sound starts|no sound) (.*)", line)
                if sleep_test and heard is not None:
                    if sound_check is not None:
                        print("host: FAIL not listened " + sound_check.what)
                        failures += 1
                    sound_check = SoundCheck(sound, heard.group(2),
                                             heard.group(1) == "no sound",
                                             SoundCheck.FIRST_LIMIT
                                             if heard.group(1)
                                             == "sound starts"
                                             else SoundCheck.LIMIT)
                if "stab: shot" in line:
                    qmp.shot(os.path.join(out, line.split()[-1] + ".ppm"))
                if line.endswith("stab: done"):
                    done = True
                    deadline = time.time()
        print("boot to end %.0f s" % (time.time() - boot))
        if must_end and not done:
            print("FAIL the test did not end")
            failures += 1
        for part in sorted(missing):
            print("FAIL no line \"%s\"" % part)
            failures += 1
        if s0ix:
            if sleep_auto:
                failures += check_lps0(lps0_calls, 2 if ["automatic", "true"]
                                       in sleep_lines else 0, "")
            elif sleep_devices:
                failures += check_lps0(lps0_calls, 6, "")
            else:
                failures += check_lps0(lps0_calls, 10, LPS0_ENTER)
        if failures:
            print("FAILED, %d failure(s)" % failures)
            return 1
        return 0
    finally:
        qemu.terminate()
        try:
            qemu.wait(timeout=15)
        except subprocess.TimeoutExpired:
            qemu.kill()


if __name__ == "__main__":
    sys.exit(main())
