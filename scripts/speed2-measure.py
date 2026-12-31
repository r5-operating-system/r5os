#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
"""Time boot, program start and file work on a private copy of r5-os.image.

Does not call scripts/run-qemu-r5.sh and does not stop another QEMU.
KVM, -cpu host, 12 CPUs, as in the speed round:

    python3 scripts/speed2-measure.py --label baseline

The guest program is scripts/speed2.cpp, cross-compiled here. A second BFS
disk holds the 1 GB files so the system image does not have to: one written
here before the boot, so the guest reads it from the disk and not from the
cache, and one the guest writes. app_quit_stress and window_stress
(distro/tests/app_server) run after the copies. Logs land in
generated/speed2/<label>/ and the private image copies are removed at the
end (pass --keep to leave them).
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

# The WSL folder with the Haiku tree; R5_WSL_BASE overrides it.
BASE = os.environ.get("R5_WSL_BASE", os.path.expanduser("~/r5os"))
HAIKU = os.path.join(BASE, "haiku")
IMAGE = HAIKU + "/generated.x86_64/r5-os.image"
BFS = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
       "bfs_shell/bfs_shell")
CREATE = (HAIKU + "/generated.x86_64/objects/linux/x86_64/release/tools/"
          "create_image")
CXX = (HAIKU + "/generated.x86_64/cross-tools-x86_64/bin/"
       "x86_64-unknown-haiku-g++")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUEST = os.path.join(ROOT, "scripts", "speed2-guest.sh")
SOURCE = os.path.join(ROOT, "scripts", "speed2.cpp")


def bfs(image, commands, timeout=180):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([BFS, image], input=text, capture_output=True,
                         text=True, timeout=timeout)
    return run.stdout + run.stderr


def wait_serial(path, text, timeout, qmp=None, enter_every=None):
    end = time.time() + timeout
    next_enter = time.time() + (enter_every or 0)
    while time.time() < end:
        try:
            with open(path, errors="replace") as handle:
                if text in handle.read():
                    return True
        except OSError:
            pass
        if qmp is not None and enter_every and time.time() >= next_enter:
            qmp.key("ret")
            next_enter = time.time() + enter_every
        time.sleep(0.5)
    return False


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


def compile_guest(out):
    binary = os.path.join(out, "speed2")
    include = os.path.join(HAIKU, "headers", "private", "interface")
    run = subprocess.run(
        [CXX, "-O2", "-Wall", "-o", binary, SOURCE, "-I" + include, "-lbe"],
        capture_output=True, text=True)
    if run.returncode != 0:
        sys.stderr.write(run.stdout)
        sys.stderr.write(run.stderr)
        raise SystemExit("speed2 did not compile")
    return binary


def compile_stress(out):
    """The #3933 stress tools, built as scripts/build-stability-tests.sh
    builds them."""
    libs = os.path.join(HAIKU, "generated.x86_64", "objects", "haiku",
                        "x86_64", "release", "kits")
    names = []
    for name in ("app_quit_stress", "window_stress"):
        source = os.path.join(ROOT, "distro", "tests", "app_server",
                              name + ".cpp")
        binary = os.path.join(out, name)
        run = subprocess.run(
            [CXX, "-O2", "-Wall", "-o", binary, source, "-L" + libs, "-lbe"],
            capture_output=True, text=True)
        if run.returncode != 0:
            sys.stderr.write(run.stdout + run.stderr)
            raise SystemExit(name + " did not compile")
        names.append(name)
    return names


def make_data_disk(path):
    if os.path.exists(path):
        os.remove(path)
    subprocess.run([CREATE, "-i5120M", "-c", path], check=True)
    run = subprocess.run(
        [BFS, "--initialize", path, "speed2", "block_size 2048"],
        capture_output=True, text=True)
    if run.returncode != 0:
        sys.stderr.write(run.stdout + run.stderr)
        raise SystemExit("data disk was not initialized")
    # The cold file: written here, so the guest finds none of it in its cache.
    cold = path + ".cold"
    try:
        with open(cold, "wb") as handle:
            block = bytes(range(256)) * 4096
            for _ in range(1024):
                handle.write(block)
        text = bfs(path, ["cp :%s myfs/big-cold.bin" % cold,
                          "chmod 644 myfs/big-cold.bin"], timeout=1800)
    finally:
        if os.path.exists(cold):
            os.remove(cold)
    if "Unmounting FS failed" in text:
        sys.stderr.write(text)
        raise SystemExit("cold file was not written to the data disk")


def plant(image, stage, out, extra=()):
    drivers = "myfs/system/settings/kernel/drivers"
    boot = "myfs/home/users/user/config/settings/boot"
    commands = [
        "mkdir myfs/home/users/user/speed2",
        "mkdir myfs/home/users/user/config",
        "mkdir myfs/home/users/user/config/settings",
        "mkdir myfs/system/settings/kernel",
        "mkdir " + drivers,
        "mkdir " + boot,
        "rm myfs/home/users/user/speed2/speed2",
        "rm myfs/home/users/user/speed2/guest.sh",
        "rm " + boot + "/UserBootscript",
        "rm " + drivers + "/kernel",
        "cp :%s/speed2 myfs/home/users/user/speed2/speed2" % stage,
        "cp :%s/guest.sh myfs/home/users/user/speed2/guest.sh" % stage,
        "cp :%s/UserBootscript %s/UserBootscript" % (stage, boot),
        "cp :%s/kernel %s/kernel" % (stage, drivers),
        "mkdir myfs/system/settings/launch",
        "rm myfs/system/settings/launch/speed2-disk",
        "cp :%s/speed2-disk myfs/system/settings/launch/speed2-disk" % stage,
        "rm myfs/home/users/user/speed2/mount-disk.sh",
        "cp :%s/mount-disk.sh myfs/home/users/user/speed2/mount-disk.sh" % stage,
        "chmod 755 myfs/home/users/user/speed2/speed2",
        "chmod 755 myfs/home/users/user/speed2/mount-disk.sh",
        "chmod 755 myfs/home/users/user/speed2/guest.sh",
        "chmod 755 %s/UserBootscript" % boot,
    ]
    for name in extra:
        commands += [
            "rm myfs/home/users/user/speed2/" + name,
            "cp :%s/%s myfs/home/users/user/speed2/%s" % (stage, name, name),
            "chmod 755 myfs/home/users/user/speed2/" + name,
        ]
    # Try R5, as the test signs in (installer audit H1).
    r5_try_image.plant(bfs, image, stage)
    text = bfs(image, commands)
    if "Unmounting FS failed" in text:
        print(text)
        raise SystemExit("bfs_shell did not write the image")
    got = bfs(image, ["cat myfs/home/users/user/config/settings/boot/UserBootscript"])
    if "speed2/guest.sh" not in got:
        print(got)
        raise SystemExit("UserBootscript is not in the image")
    print("planted speed2")


def main():
    args = sys.argv[1:]
    label = "baseline"
    smp = "12"
    memory = "4096"
    source = IMAGE
    keep = False
    again = False
    if "--label" in args:
        i = args.index("--label")
        label = args[i + 1]
        del args[i:i + 2]
    if "--smp" in args:
        i = args.index("--smp")
        smp = args[i + 1]
        del args[i:i + 2]
    if "--memory" in args:
        i = args.index("--memory")
        memory = args[i + 1]
        del args[i:i + 2]
    if "--image" in args:
        i = args.index("--image")
        source = args[i + 1]
        del args[i:i + 2]
    if "--keep" in args:
        keep = True
        args.remove("--keep")
    if "--again" in args:
        again = True
        keep = True
        args.remove("--again")
    if args:
        raise SystemExit("unknown arguments: %s" % " ".join(args))

    out = os.path.join(ROOT, "generated", "speed2", label)
    os.makedirs(out, exist_ok=True)
    work = os.path.join(BASE, "speed2-" + label)
    os.makedirs(work, exist_ok=True)
    image = os.path.join(work, "r5-os.image")
    data = os.path.join(work, "data.image")
    serial = os.path.join(out, "serial.log")
    qmp_path = os.path.join(work, "qmp.sock")

    if subprocess.run(["pgrep", "-f", "R5-speed2-" + label],
                      stdout=subprocess.DEVNULL).returncode == 0:
        raise SystemExit("R5-speed2-%s is already running" % label)

    print("compiling speed2")
    binary = compile_guest(work)
    print("compiling app_quit_stress and window_stress")
    stress = compile_stress(work)
    if again:
        if not os.path.exists(image):
            raise SystemExit("no image to boot again: %s" % image)
        if not os.path.exists(data):
            print("creating 5 GB data disk with a 1 GB cold file")
            make_data_disk(data)
        print("booting the same image again")
    else:
        print("creating 5 GB data disk with a 1 GB cold file")
        make_data_disk(data)
        print("copying", source)
        if os.path.exists(image):
            os.remove(image)
        shutil.copyfile(source, image)

    stage = os.path.join(work, "stage")
    os.makedirs(stage, exist_ok=True)
    shutil.copy(binary, os.path.join(stage, "speed2"))
    for name in stress:
        shutil.copy(os.path.join(work, name), os.path.join(stage, name))
    with open(GUEST, newline="") as handle:
        guest = handle.read().replace("\r\n", "\n")
    with open(os.path.join(stage, "guest.sh"), "w", newline="\n") as handle:
        handle.write(guest)
    bootscript = ("#!/bin/sh\n"
                  "/bin/sh /boot/home/users/user/speed2/guest.sh"
                  " > /boot/home/users/user/speed2/run.txt 2>&1 &\n")
    # The user kernel settings file replaces the system one, so
    # load_symbols (the only setting the image turns on) has to stay.
    kernel = ("load_symbols true\n"
              "syslog_time_stamps true\n"
              "syslog_max_size 4M\n"
              "r5_speed_stats true\n")
    with open(os.path.join(stage, "UserBootscript"), "w", newline="\n") as handle:
        handle.write(bootscript)
    with open(os.path.join(stage, "kernel"), "w", newline="\n") as handle:
        handle.write(kernel)
    # The signed-in account cannot mount. launch_daemon runs this as root.
    mount_sh = (
        "#!/bin/sh\n"
        "say() { printf 'speed2: %s\\n' \"$*\" > /dev/dprintf 2>/dev/null; }\n"
        "mkdir -p /speed2\n"
        "i=0\n"
        "while [ \"$i\" -lt 30 ]; do\n"
        "\tif mount 2>/dev/null | grep -q ' /speed2 '; then\n"
        "\t\tchmod 1777 /speed2\n"
        "\t\tsay 'data disk mounted'\n"
        "\t\texit 0\n"
        "\tfi\n"
        "\tif [ -e /dev/disk/ata/0/slave/raw ]; then\n"
        "\t\tmount -t bfs /dev/disk/ata/0/slave/raw /speed2 && chmod 1777 /speed2\n"
        "\tfi\n"
        "\ti=$((i + 1))\n"
        "\tsleep 1\n"
        "done\n"
        "say 'data disk not mounted'\n"
        "exit 1\n")
    job = ("job x-vnd.R5OS-speed2-disk {\n"
           "\tlaunch /bin/sh /boot/home/users/user/speed2/mount-disk.sh\n"
           "\ton initial_volumes_mounted\n"
           "}\n")
    with open(os.path.join(stage, "mount-disk.sh"), "w", newline="\n") as handle:
        handle.write(mount_sh)
    with open(os.path.join(stage, "speed2-disk"), "w", newline="\n") as handle:
        handle.write(job)
    plant(image, stage, out, stress)

    for name in (serial, qmp_path):
        if os.path.exists(name):
            os.remove(name)

    started = time.time()
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-speed2-" + label,
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", memory,
        "-smp", smp, "-display", "none",
        "-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image,
        "-drive", "file=%s,format=raw,if=ide,index=1,media=disk" % data,
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL)
    print("qemu pid", qemu.pid, "smp", smp, "mem", memory)
    code = 1
    try:
        time.sleep(2)
        qmp = Qmp(qmp_path)
        if not wait_serial(serial, "speed2: start", 360, qmp, 15):
            print("FAIL speed2 did not start (Sign in?)")
            return 1
        boot_s = time.time() - started
        print("guest started after %.1f s" % boot_s)
        with open(os.path.join(out, "host-boot.txt"), "w") as handle:
            handle.write("host_seconds_to_speed2_start %.3f\n" % boot_s)
        # The stress tools alone may take up to 25 minutes.
        if wait_serial(serial, "speed2: done", 3600):
            print("guest done after %.1f s" % (time.time() - started))
            time.sleep(2)
            qmp.call("system_powerdown")
            try:
                qemu.wait(timeout=180)
                print("powered off")
            except subprocess.TimeoutExpired:
                print("no power off after 180 s")
                qemu.kill()
                qemu.wait()
            code = 0
        else:
            print("FAIL speed2 did not finish")
            code = 1
    finally:
        if qemu.poll() is None:
            qemu.kill()
            qemu.wait()
    copied = bfs(image, [
        "cp myfs/home/users/user/speed2/run.txt :%s/run.txt" % out,
        "cp myfs/home/users/user/speed2/boot-done.txt :%s/boot-done.txt" % out,
    ])
    print(copied[-500:])
    run_txt = os.path.join(out, "run.txt")
    if os.path.exists(run_txt):
        with open(run_txt, errors="replace") as handle:
            print(handle.read())
    else:
        print("FAIL no run.txt")
        code = 1
    if not keep:
        shutil.rmtree(work, ignore_errors=True)
        print("removed the private image copies and", work)
    return code


if __name__ == "__main__":
    sys.exit(main())
