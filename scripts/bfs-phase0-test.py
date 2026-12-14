#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""BFS NeXTgen phase 0, round A: fill, check, remount, rename, break.

Works on its own copy of the image (never the shared one) and stops only
the QEMU it started. Two boots:

1. "fill": bfs_shell makes an empty BFS disk; the guest fills it with
   2000 files with attributes in two indices, deletes nine of every ten,
   runs checkfs -c, remounts and compares a manifest, and renames the
   volume while mounted (must fail) and unmounted (must work). The host
   then reads the disk: the new name, a clean super block, and how many
   leaves the big directory has left (merged after the deletes).
2. "broken": the host copies the disk twice and breaks the copies on
   purpose, the way the crash tickets describe:
   A: a name index entry points at a block that is no inode (a stale
      entry, and its file is missing from the index), and an attribute in
      an inode claims to run past the inode. checkfs -c must report all
      three, checkfs must repair them, a second checkfs -c must not.
   B: a leaf of a directory links to itself, and a duplicate array claims
      100 values in a slot of 7. Listing and querying must end with an
      error, not hang the system or crash it.
   Disk B is also run through the host's bfs_shell first, with a timeout.

HAIKU_TREE is the Haiku tree (bfs_shell, the cross compiler and headers).

Usage: scripts/bfs-phase0-test.py IMAGE OUT
"""

import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import time

sys.stdout.reconfigure(line_buffering=True)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOME = "myfs/home/users/user"

SUPER_BLOCK_MAGIC1 = 0x42465331
SUPER_BLOCK_DISK_CLEAN = 0x434C454E
BPLUSTREE_MAGIC = 0x69F6C2E8
BPLUSTREE_NULL = -1
INODE_SMALL_DATA = 232


class Bfs:
    """Just enough of BFS to find a node of a B+tree and change it."""

    def __init__(self, path):
        self.file = open(path, "r+b")
        data = self.read(512, 512)
        (self.name, magic1, _, self.block_size, self.block_shift,
         self.num_blocks, _, self.inode_size, _, _, self.ag_shift, _,
         self.flags) = struct.unpack_from("<32siiIIqqiiiiii", data)
        if magic1 != SUPER_BLOCK_MAGIC1:
            raise SystemExit("%s: no BFS super block" % path)
        self.name = self.name.split(b"\0")[0].decode()
        self.root = self.run(data, 116)
        self.indices = self.run(data, 124)

    def read(self, offset, size):
        self.file.seek(offset)
        return self.file.read(size)

    def write(self, offset, data):
        self.file.seek(offset)
        self.file.write(data)

    def run(self, data, offset):
        group, start, _ = struct.unpack_from("<iHH", data, offset)
        return (group << self.ag_shift) + start

    def inode(self, block):
        return self.read(block << self.block_shift, self.inode_size)

    def stream_runs(self, block):
        """The block runs of a node's data, in order (direct and indirect)."""
        node = self.inode(block)
        runs = []
        for i in range(12):
            group, start, length = struct.unpack_from("<iHH", node, 72 + 8 * i)
            if length:
                runs.append(((group << self.ag_shift) + start, length))
        group, start, length = struct.unpack_from("<iHH", node, 176)
        if length:
            first = (group << self.ag_shift) + start
            data = self.read(first << self.block_shift,
                             length << self.block_shift)
            for i in range(len(data) // 8):
                group, start, count = struct.unpack_from("<iHH", data, 8 * i)
                if count:
                    runs.append(((group << self.ag_shift) + start, count))
        return runs

    def disk_offset(self, block, position):
        for start, length in self.stream_runs(block):
            size = length << self.block_shift
            if position < size:
                return (start << self.block_shift) + position
            position -= size
        raise SystemExit("offset %d is past the direct and indirect runs of "
                         "node %d" % (position, block))


class Tree:
    def __init__(self, bfs, block):
        self.bfs = bfs
        self.block = block
        header = bfs.read(bfs.disk_offset(block, 0), 40)
        (magic, self.node_size, _, _, self.root,
         _, self.maximum) = struct.unpack_from("<IIIIqqq", header)
        if magic != BPLUSTREE_MAGIC:
            raise SystemExit("node %d has no B+tree" % block)

    def node(self, offset):
        data = self.bfs.read(self.bfs.disk_offset(self.block, offset),
                             self.node_size)
        left, right, overflow, count, key_length = struct.unpack_from(
            "<qqqHH", data)
        lengths_at = (28 + key_length + 7) & ~7
        lengths = struct.unpack_from("<%dH" % count, data, lengths_at)
        values_at = lengths_at + 2 * count
        values = struct.unpack_from("<%dq" % count, data, values_at)
        keys = []
        previous = 0
        for end in lengths:
            keys.append(data[28 + previous:28 + end])
            previous = end
        return {"offset": offset, "left": left, "right": right,
                "leaf": overflow == BPLUSTREE_NULL, "overflow": overflow,
                "keys": keys, "values": values, "values_at": values_at}

    def first_leaf(self):
        node = self.node(self.root)
        for _ in range(64):
            if node["leaf"]:
                return node
            node = self.node(node["values"][0] if node["values"]
                             else node["overflow"])
        raise SystemExit("no leaf under the root of node %d" % self.block)

    def leaves(self):
        node = self.first_leaf()
        seen = []
        while True:
            seen.append(node)
            if node["right"] == BPLUSTREE_NULL or len(seen) > 100000:
                return seen
            node = self.node(node["right"])

    def find(self, key):
        for node in self.leaves():
            for index, found in enumerate(node["keys"]):
                if found == key:
                    return node, index
        raise SystemExit("key %r is not in node %d" % (key, self.block))

    def value(self, key):
        node, index = self.find(key)
        return node["values"][index]

    def set_value(self, key, value):
        node, index = self.find(key)
        at = self.bfs.disk_offset(self.block, node["offset"]
                                  + node["values_at"] + 8 * index)
        self.bfs.write(at, struct.pack("<q", value))

    def write_node_link(self, node, field, value):
        offset = {"left": 0, "right": 8}[field]
        at = self.bfs.disk_offset(self.block, node["offset"] + offset)
        self.bfs.write(at, struct.pack("<q", value))


def lookup(bfs, path):
    block = bfs.root
    for part in path.split("/"):
        block = Tree(bfs, block).value(part.encode())
    return block


def index_tree(bfs, name):
    return Tree(bfs, Tree(bfs, bfs.indices).value(name.encode()))


def fill_results(disk):
    """What boot 1 left on the disk; returns a list of failures."""
    failures = []
    bfs = Bfs(disk)
    print("volume name %r, flags %#x" % (bfs.name, bfs.flags))
    if bfs.name != "phase0-renamed":
        failures.append("the unmounted rename did not reach the disk")
    if bfs.flags != SUPER_BLOCK_DISK_CLEAN:
        failures.append("the super block is not clean")
    big = Tree(bfs, lookup(bfs, "big"))
    leaves = big.leaves()
    keys = sum(len(leaf["keys"]) for leaf in leaves)
    print("big: %d keys in %d leaves (%d bytes in the tree)"
          % (keys, len(leaves), big.maximum))
    # 200 files and "." and "..": without the merge the 2000 files leave
    # 30 to 60 leaves behind; merged, about 3 KiB of keys fit in far fewer.
    if keys != 202:
        failures.append("big has %d entries, not 202" % keys)
    if len(leaves) >= 30:
        failures.append("big kept %d leaves for %d keys: no merge"
                        % (len(leaves), keys))
    for name in ("name", "phase0_tag", "phase0_n"):
        tree = index_tree(bfs, name)
        leaves = tree.leaves()
        print("index %s: %d keys in %d leaves" % (
            name, sum(len(leaf["keys"]) for leaf in leaves), len(leaves)))
    bfs.file.close()
    return failures


def break_disk_a(disk):
    bfs = Bfs(disk)
    names = index_tree(bfs, "name")
    # A stale entry: phase0_m now names a block of the root directory's
    # B+tree, which is no inode. Its file is then missing from the index.
    not_an_inode = bfs.stream_runs(bfs.root)[0][0]
    names.set_value(b"phase0_m", not_an_inode)
    # An attribute in the inode that claims to run past the inode.
    block = lookup(bfs, "phase0_small")
    node = bfs.inode(block)
    offset = INODE_SMALL_DATA
    while offset + 8 <= bfs.inode_size:
        _, name_size, data_size = struct.unpack_from("<IHH", node, offset)
        if name_size == 0:
            raise SystemExit("phase0_small has no note attribute")
        name = node[offset + 8:offset + 8 + name_size]
        if name == b"note":
            bfs.write((block << bfs.block_shift) + offset + 6,
                      struct.pack("<H", 0xF000))
            break
        offset += 8 + name_size + 3 + data_size + 1
    else:
        raise SystemExit("phase0_small has no note attribute")
    print("A: name index entry phase0_m -> block %d; note of inode %d "
          "claims 0xF000 bytes" % (not_an_inode, block))
    bfs.file.close()


def break_disk_b(disk):
    bfs = Bfs(disk)
    big = Tree(bfs, lookup(bfs, "big"))
    leaf = big.first_leaf()
    big.write_node_link(leaf, "right", leaf["offset"])
    names = index_tree(bfs, "name")
    link = names.value(b"same")
    kind = (link >> 62) & 3
    if kind == 3:
        node = link & 0x3FFFFFFFFFFFFC00
        fragment = link & 0x3FF
        at = node + fragment * 64
        count = 100
    elif kind == 2:
        at = (link & 0x3FFFFFFFFFFFFC00) + 16
        count = 1000
    else:
        raise SystemExit("name index: \"same\" has no duplicates (%#x)" % link)
    bfs.write(bfs.disk_offset(names.block, at), struct.pack("<q", count))
    print("B: big leaf at %d links to itself; duplicate array of \"same\" "
          "at %d claims %d values" % (leaf["offset"], at, count))
    bfs.file.close()


def bfs_shell(bfs_path, image, commands, timeout=120):
    text = "\n".join(commands + ["quit"]) + "\n"
    run = subprocess.run([bfs_path, image], input=text, capture_output=True,
                         text=True, timeout=timeout)
    return run.returncode, run.stdout + run.stderr


def qmp(path):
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
        file.write(json.dumps(message) + "\n")
        file.flush()
        while True:
            reply = json.loads(file.readline())
            if "return" in reply or "error" in reply:
                return reply
    call("qmp_capabilities")
    return call


def boot(image, disks, out, label, deadline_seconds):
    """Boots, prints the guest's lines, returns them when it says done."""
    serial = os.path.join(out, "serial-%s.log" % label)
    qmp_path = os.path.join(out, "qmp.sock")
    for path in (serial, qmp_path):
        if os.path.exists(path):
            os.remove(path)
    drives = ["-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image]
    for number, disk in enumerate(disks, 1):
        drives += ["-drive", "file=%s,format=raw,if=ide,index=%d,media=disk"
                   % (disk, number)]
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-bfs0",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none"] + drives + [
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    seen = []
    finished = False
    try:
        time.sleep(1)
        call = qmp(qmp_path)
        started = False
        next_enter = time.time() + 25
        deadline = time.time() + 420
        while time.time() < deadline and not finished:
            time.sleep(0.5)
            try:
                with open(serial, errors="replace") as f:
                    lines = [line.strip() for line in f
                             if "bfs0:" in line or "PANIC" in line
                             or "kernel debugger" in line.lower()]
            except OSError:
                lines = []
            if not started and time.time() >= next_enter:
                call("send-key", keys=[{"type": "qcode", "data": "ret"}])
                next_enter = time.time() + 15
            for line in lines[len(seen):]:
                seen.append(line)
                print(line)
                if "bfs0: start" in line:
                    started = True
                    deadline = time.time() + deadline_seconds
                if "PANIC" in line or "kernel debugger" in line.lower():
                    deadline = 0
                if line.endswith("bfs0: done"):
                    finished = True
        call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()
    if not finished:
        print("FAIL %s: the guest did not finish (last line above)" % label)
    return finished, [line[line.index("bfs0:") + 6:] for line in seen
                      if "bfs0:" in line]


def plant(bfs_path, image, stage, files):
    commands = []
    for name, source in files:
        commands += ["rm %s/%s" % (HOME, name),
                     "cp :%s %s/%s" % (source, HOME, name)]
    code, text = bfs_shell(bfs_path, image, commands)
    listed = bfs_shell(bfs_path, image, ["ls %s" % HOME])[1]
    if "Unmounting FS failed" in text or any(
            name not in listed for name, _ in files):
        print(text)
        raise SystemExit("FAIL bfs_shell did not write the image")


def write_text(path, text):
    with open(path, "w", newline="\n") as f:
        f.write(text)


def find_cross_tool(haiku, name):
    tools = os.path.join(haiku, "generated.x86_64")
    direct = os.path.join(tools, "cross-tools-x86_64/bin/"
                          "x86_64-unknown-haiku-" + name)
    if os.path.exists(direct):
        return direct
    if os.path.isdir(tools):
        for entry in os.listdir(tools):
            candidate = os.path.join(tools, entry, "cross-tools-x86_64/bin/"
                                     "x86_64-unknown-haiku-" + name)
            if os.path.exists(candidate):
                return candidate
    raise SystemExit("x86_64-unknown-haiku-%s was not found under %s"
                     % (name, tools))


def main():
    if len(sys.argv) != 3:
        print("usage: bfs-phase0-test.py IMAGE OUT")
        return 2
    image_src, out = sys.argv[1], os.path.abspath(sys.argv[2])
    haiku = os.environ.get("HAIKU_TREE") or os.environ.get("HAIKU")
    if not haiku:
        print("set HAIKU_TREE to the Haiku tree")
        return 2
    bfs_path = (haiku + "/generated.x86_64/objects/linux/x86_64/release/"
                "tools/bfs_shell/bfs_shell")
    os.makedirs(out, exist_ok=True)
    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    image = os.path.join(out, "r5.image")
    disk = os.path.join(out, "bfs0.img")
    failures = []

    print("copy", image_src)
    shutil.copy(image_src, image)
    with open(disk, "wb") as f:
        f.truncate(256 << 20)
    run = subprocess.run([bfs_path, "--initialize", disk, "phase0"],
                         capture_output=True, text=True, timeout=120)
    if run.returncode != 0:
        print(run.stdout + run.stderr)
        return 1

    rename = os.path.join(stage, "bfs0-rename")
    headers = os.path.join(haiku, "headers/private")
    subprocess.check_call([
        find_cross_tool(haiku, "g++"), "-O2", "-I" + headers + "/storage",
        "-I" + headers + "/shared", "-o", rename,
        os.path.join(ROOT, "scripts/bfs-phase0-rename.cpp"), "-lbe"])
    with open(os.path.join(ROOT, "scripts/bfs-phase0-guest.sh"),
              newline="") as f:
        write_text(os.path.join(stage, "bfs0-guest"),
                   f.read().replace("\r\n", "\n"))
    write_text(os.path.join(stage, "bfs0-job"),
               "job x-vnd.R5OS-bfs0-test {\n"
               "\tlaunch /bin/sh /boot/home/users/user/bfs0-guest\n"
               "\ton initial_volumes_mounted\n"
               "}\n")
    write_text(os.path.join(stage, "mode-fill"), "fill\n")
    write_text(os.path.join(stage, "mode-broken"), "broken\n")
    bfs_shell(bfs_path, image, ["mkdir myfs/system/settings/launch"])
    code, text = bfs_shell(bfs_path, image, [
        "rm myfs/system/settings/launch/bfs0-test",
        "cp :%s/bfs0-job myfs/system/settings/launch/bfs0-test" % stage])
    plant(bfs_path, image, stage, [
        ("bfs0-guest", os.path.join(stage, "bfs0-guest")),
        ("bfs0-rename", rename),
        ("bfs0-mode", os.path.join(stage, "mode-fill"))])

    # Boot 1: fill.
    finished, lines = boot(image, [disk], out, "fill", 1800)
    if not finished:
        return 1
    expected_ok = ["mount ok", "mkindex-tag ok", "mkindex-n ok",
                   "small-attr ok", "long-attr ok", "check-mounted ok",
                   "check-mounted errors 0", "unmount ok", "remount ok",
                   "compare ok", "check-remounted ok",
                   "check-remounted errors 0", "unmount-2 ok",
                   "mount-renamed ok", "unmount-3 ok"]
    for line in expected_ok:
        if line not in lines:
            failures.append("boot 1: no \"%s\"" % line)
    if not any(line.startswith("rename-mounted 1") for line in lines):
        failures.append("boot 1: renaming a mounted volume did not fail")
    if not any(line.startswith("rename-unmounted 0 rename 0 phase0-renamed")
               for line in lines):
        failures.append("boot 1: renaming the unmounted volume failed")
    failures += fill_results(disk)

    # Break two copies.
    disk_a = os.path.join(out, "bfs0-a.img")
    disk_b = os.path.join(out, "bfs0-b.img")
    shutil.copy(disk, disk_a)
    shutil.copy(disk, disk_b)
    break_disk_a(disk_a)
    break_disk_b(disk_b)

    # Disk B in the host's bfs_shell: the same BFS code; a hang is a
    # timeout, a crash a signal.
    copy = os.path.join(out, "bfs0-b-shell.img")
    shutil.copy(disk_b, copy)
    try:
        code, text = bfs_shell(bfs_path, copy, [
            "ls myfs/big", "query name==same", "checkfs -c"], timeout=180)
        print("bfs_shell on disk B: exit %d, %d lines" % (
            code, len(text.splitlines())))
        if code < 0:
            failures.append("bfs_shell crashed on disk B (signal %d)" % -code)
    except subprocess.TimeoutExpired:
        failures.append("bfs_shell hung on disk B")
    os.remove(copy)

    # Boot 2: broken.
    plant(bfs_path, image, stage, [
        ("bfs0-mode", os.path.join(stage, "mode-broken"))])
    finished, lines = boot(image, [disk_a, disk_b], out, "broken", 900)
    if not finished:
        return 1
    if "b done" not in lines:
        failures.append("boot 2: disk B did not finish")

    def section(label):
        return " ".join(line for line in lines if line.startswith(label + ":"))

    before = section("a-check")
    after = section("a-check-after")
    for text in ("missing from an index", "index holds entries",
                 "attribute runs past the inode"):
        if text not in before:
            failures.append("boot 2: checkfs -c did not report \"%s\"" % text)
        if text in after:
            failures.append("boot 2: \"%s\" is still there after the "
                            "repair" % text)
    if "a-check-after errors 0" not in lines:
        failures.append("boot 2: checkfs -c after the repair is not clean")
    if not any(line.startswith("a-query-after 0") and "phase0_m" in line
               for line in lines):
        failures.append("boot 2: the query does not find phase0_m after "
                        "the repair")

    os.remove(image)
    for path in (disk, disk_a, disk_b):
        os.remove(path)
    if failures:
        for failure in failures:
            print("FAIL", failure)
        return 1
    print("bfs-phase0-test: passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
