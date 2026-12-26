#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""BFS NeXTgen phase 0, round A: fill, check, remount, rename, break, crash.

Works on its own copy of the image (never the shared one) and stops only
the QEMU it started. Boots 1 to 3, then the crash boots:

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
   B: a leaf of a directory links back to the first leaf, an inner node
      of an index points back at the root, a duplicate chain loops, a
      duplicate array claims 100 values in a slot of 7, and the free list
      of a directory points at a live leaf. Listing and querying must end
      with an error, not hang the system or crash it; new files must not
      overwrite old ones.
   Disk B is also run through the host's bfs_shell first, with a timeout.
3. "grow": three more copies. F: the name index is empty, and the blocks of
   a file, where the allocator would take the next ones, are marked free.
   The repair must add hundreds of names: the index grows by more than
   64 KB, none of it in blocks that are in use, and all of it marked used
   afterwards. H: folders that cannot be opened, with files in them, must
   stay, and their blocks as well. G: a leaf in the middle of a
   folder claims to be the last one, so the walk ends early without an
   error: the repair must leave the block bitmap as it is, and end with
   an error that says so.
4. Crash boots: many name index entries are broken, checkfs repairs them
   and QEMU is killed while it runs; then, BFS0_CRASH_ROUNDS times (3), a
   loop creates and deletes files and QEMU is killed after 5 to 30 s.
   After each kill a boot mounts the disk (the log is replayed): the name
   index must not be empty, and after one repair checkfs -c must be clean.

HAIKU_STOCK_BFS_SHELL (required) is a bfs_shell built from unmodified
Haiku: it lists, queries and checks the disks after boot 1 and after the
crash boots (a volume this driver wrote must stay readable by Haiku).
scripts/build-stock-bfs-shell.sh builds one and prints its path.

HAIKU_TREE is the Haiku tree (bfs_shell, the cross compiler and headers).

Usage: scripts/bfs-phase0-test.py IMAGE OUT
"""

import json
import os
import random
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
B_BAD_VALUE = -2147483643
INODE_SMALL_DATA = 232

# Parts of the test that could not be set up; printed again at the end.
WARNINGS = []
# What failed so far; printed at the end, also when the set-up breaks.
FAILURES = []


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
        (magic, self.node_size, self.levels, _, self.root,
         self.free, self.maximum) = struct.unpack_from("<IIIIqqq", header)
        if magic != BPLUSTREE_MAGIC:
            raise SystemExit("node %d has no B+tree" % block)

    def links(self, offset):
        """The left and right link of any node, also a duplicate node, which
        holds a duplicate array after them instead of keys."""
        left, right = struct.unpack_from("<qq", self.bfs.read(
            self.bfs.disk_offset(self.block, offset), 16))
        return left, right

    def node(self, offset):
        data = self.bfs.read(self.bfs.disk_offset(self.block, offset),
                             self.node_size)
        left, right, overflow, count, key_length = struct.unpack_from(
            "<qqqHH", data)
        lengths_at = (28 + key_length + 7) & ~7
        if lengths_at + 10 * count > self.node_size:
            raise SystemExit("node %d of the tree of inode %d is no key node "
                             "(%d keys, key length %d in %d bytes)"
                             % (offset, self.block, count, key_length,
                                self.node_size))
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
        # A string attribute keeps its trailing null byte in the index
        # (addattr writes it, Index::Update() takes the length as it is).
        for node in self.leaves():
            for index, found in enumerate(node["keys"]):
                if found == key or found == key + b"\0":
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


def node_bytes(tree, offset):
    """Where a node of \a tree is on the disk, and its bytes."""
    at = tree.bfs.disk_offset(tree.block, offset)
    return at, tree.bfs.read(at, tree.node_size)


def inode_name(bfs, block):
    """The name in a node's name item (FILE_NAME_NAME, 0x13)."""
    node = bfs.inode(block)
    offset = INODE_SMALL_DATA
    while offset + 8 <= bfs.inode_size:
        _, name_size, data_size = struct.unpack_from("<IHH", node, offset)
        if name_size == 0:
            break
        data = offset + 8 + name_size + 3
        if name_size == 1 and node[offset + 8] == 0x13:
            return node[data:data + data_size].split(b"\0")[0].decode()
        offset = data + data_size + 1
    raise SystemExit("inode %d has no name item" % block)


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
    deep = Tree(bfs, lookup(bfs, "deep"))
    leaves = deep.leaves()
    print("deep: %d keys in %d leaves, %d levels" % (
        sum(len(leaf["keys"]) for leaf in leaves), len(leaves), deep.levels))
    if deep.levels < 3:
        failures.append("deep has only %d levels" % deep.levels)
    deep_node = bfs.inode(lookup(bfs, "deep"))
    indirect = struct.unpack_from("<iHH", deep_node, 176)[2]
    print("deep: %d block runs, indirect run %s" % (
        len(bfs.stream_runs(lookup(bfs, "deep"))),
        "used" if indirect else "NOT used (WARN: the walk through indirect "
        "runs is not covered)"))
    if not indirect:
        WARNINGS.append("deep does not use an indirect run: the walk "
                        "through indirect runs is not covered")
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
    # A broken tree: a leaf of phase0_n whose left link points at itself.
    # Validate() finds it, and the repair rebuilds the index as a whole.
    numbers = index_tree(bfs, "phase0_n")
    leaves = numbers.leaves()
    if len(leaves) < 2:
        raise SystemExit("phase0_n has only one leaf")
    numbers.write_node_link(leaves[1], "left", leaves[1]["offset"])
    # A stale entry in size and in last_modified: the first entry that is no
    # duplicate link names a block that is no inode.
    for name in ("size", "last_modified"):
        tree = index_tree(bfs, name)
        for leaf in tree.leaves():
            plain = [i for i, value in enumerate(leaf["values"])
                     if (value >> 62) & 3 == 0]
            if plain:
                at = bfs.disk_offset(tree.block, leaf["offset"]
                                     + leaf["values_at"] + 8 * plain[0])
                bfs.write(at, struct.pack("<q", not_an_inode))
                break
        else:
            raise SystemExit("%s has no entry without duplicates" % name)
    # An attribute name without its null byte.
    block = lookup(bfs, "phase0_nul")
    node = bfs.inode(block)
    offset = INODE_SMALL_DATA
    while offset + 8 <= bfs.inode_size:
        _, name_size, data_size = struct.unpack_from("<IHH", node, offset)
        if name_size == 0:
            raise SystemExit("phase0_nul has no nulname attribute")
        if node[offset + 8:offset + 8 + name_size] == b"nulname":
            bfs.write((block << bfs.block_shift) + offset + 8 + name_size,
                      b"x")
            break
        offset += 8 + name_size + 3 + data_size + 1
    else:
        raise SystemExit("phase0_nul has no nulname attribute")
    print("A: name index entry phase0_m -> block %d; note of inode %d "
          "claims 0xF000 bytes; nulname of inode %d has no null byte"
          % (not_an_inode, lookup(bfs, "phase0_small"), block))
    bfs.file.close()


def break_disk_b(disk):
    bfs = Bfs(disk)
    big = Tree(bfs, lookup(bfs, "big"))
    leaves = big.leaves()
    if len(leaves) < 4:
        raise SystemExit("big has only %d leaves" % len(leaves))
    # A loop that does not lead back to where the walk started.
    leaf = leaves[3]
    big.write_node_link(leaf, "right", leaves[1]["offset"])
    # An inner node of phase0_n whose first child is the root again.
    numbers = index_tree(bfs, "phase0_n")
    root = numbers.node(numbers.root)
    if root["leaf"]:
        raise SystemExit("phase0_n has only one level")
    bfs.write(bfs.disk_offset(numbers.block, root["offset"]
                              + root["values_at"]), struct.pack("<q", root["offset"]))
    # The duplicate chain of phase0_tag "t0" (about 200 values, two nodes)
    # loops: its second node links back to the first.
    tags = index_tree(bfs, "phase0_tag")
    link = tags.value(b"t0")
    if (link >> 62) & 3 != 2:
        raise SystemExit("phase0_tag t0 is not a duplicate node chain")
    first = link & 0x3FFFFFFFFFFFFC00
    second = tags.links(first)[1]
    if second == BPLUSTREE_NULL:
        raise SystemExit("phase0_tag t0 has one duplicate node")
    tags.write_node_link({"offset": second}, "right", first)
    # The free list of deep starts at a live leaf.
    deep = Tree(bfs, lookup(bfs, "deep"))
    live = deep.leaves()[1]["offset"]
    bfs.write(bfs.disk_offset(deep.block, 24), struct.pack("<q", live))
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
    # A key length in the middle of badkey's only leaf runs past the node:
    # the first key a search looks at.
    badkey = Tree(bfs, lookup(bfs, "badkey"))
    badkey_leaf = badkey.node(badkey.root)
    badkey_count = len(badkey_leaf["keys"])
    if not badkey_leaf["leaf"] or badkey_count < 3:
        raise SystemExit("badkey is not one leaf with keys")
    lengths_at = badkey_leaf["values_at"] - 2 * badkey_count
    bfs.write(bfs.disk_offset(badkey.block, badkey_leaf["offset"] + lengths_at
                              + 2 * ((badkey_count - 1) >> 1)),
              struct.pack("<H", 0xFFF0))
    # The free list of phase0_tag starts at the second duplicate node of
    # t0: a live node that no search by key leads to.
    bfs.write(bfs.disk_offset(tags.block, 24), struct.pack("<q", second))
    # thin's first leaf becomes an inner node whose links all lead back to
    # the root: a circle of two or more nodes for every search through it.
    thin = Tree(bfs, lookup(bfs, "thin"))
    if thin.node(thin.root)["leaf"]:
        raise SystemExit("thin has only one level")
    thin_leaf = thin.first_leaf()
    bfs.write(bfs.disk_offset(thin.block, thin_leaf["offset"] + 16),
              struct.pack("<q", thin.root))
    for i in range(len(thin_leaf["values"])):
        bfs.write(bfs.disk_offset(thin.block, thin_leaf["offset"]
                                  + thin_leaf["values_at"] + 8 * i),
                  struct.pack("<q", thin.root))
    # phase0_dr "x" and "y": chains of two duplicate nodes. The first keeps
    # one value, the second claims 0x100000001 (1 when cut to 32 bits) or
    # 0 (an empty neighbour).
    drs = index_tree(bfs, "phase0_dr")
    dr_names = []
    dr_nodes = {}
    for key, bad_count in ((b"x", 0x100000001), (b"y", 0)):
        dr_link = drs.value(key)
        if (dr_link >> 62) & 3 != 2:
            raise SystemExit("phase0_dr %s is not a duplicate node chain" % key)
        dr_first = dr_link & 0x3FFFFFFFFFFFFC00
        dr_left, dr_second = drs.links(dr_first)
        if dr_left != BPLUSTREE_NULL \
                or dr_second == BPLUSTREE_NULL:
            raise SystemExit("phase0_dr %s is not a chain of two nodes" % key)
        bfs.write(bfs.disk_offset(drs.block, dr_first + 16),
                  struct.pack("<q", 1))
        dr_value = struct.unpack("<q", bfs.read(
            bfs.disk_offset(drs.block, dr_first + 24), 8))[0]
        bfs.write(bfs.disk_offset(drs.block, dr_second + 16),
                  struct.pack("<q", bad_count))
        dr_names.append(inode_name(bfs, dr_value))
        dr_nodes[key.decode()] = (dr_first, dr_second)
    # pa and pb name each other as parent (bfs_inode.parent, offset 44).
    pa, pb = lookup(bfs, "pa"), lookup(bfs, "pb")
    mask = (1 << bfs.ag_shift) - 1
    for block, other in ((pa, pb), (pb, pa)):
        bfs.write((block << bfs.block_shift) + 44, struct.pack(
            "<iHH", other >> bfs.ag_shift, other & mask, 1))
    # Not cleanly unmounted: the super block's flags say dirty.
    bfs.write(512 + 84, struct.pack("<I", 0x44495254))
    print("B: big leaf at %d links back to the second; phase0_n root's first "
          "child is the root; t0 chain loops; duplicate array of \"same\" "
          "at %d claims %d values; deep's free list starts at live leaf %d; "
          "badkey key %d of %d runs past its node; phase0_tag's free list "
          "starts at t0's duplicate node %d; thin's leaf %d leads back to "
          "the root; phase0_dr x and y (first node, second node): %s, "
          "values of %s; pa (%d) and pb (%d) name each other as parent"
          % (leaf["offset"], at, count, live, (badkey_count - 1) >> 1,
             badkey_count, second, thin_leaf["offset"], dr_nodes, dr_names,
             pa, pb))
    keep = {"t0's second duplicate node": node_bytes(tags, second)}
    for key, (first, second_node) in dr_nodes.items():
        keep["phase0_dr %s's first duplicate node" % key] = node_bytes(
            drs, first)
        keep["phase0_dr %s's second duplicate node" % key] = node_bytes(
            drs, second_node)
    bfs.file.close()
    return {"keep": keep, "dupname": "\n".join(dr_names)}


def rename_inode(bfs, block, old, new):
    """Writes another name of the same length into a node's name item (type
    FILE_NAME_TYPE, one-byte name FILE_NAME_NAME, 0x13): the folder still
    has the old one."""
    if len(old) != len(new):
        raise SystemExit("rename_inode needs names of the same length")
    node = bfs.inode(block)
    offset = INODE_SMALL_DATA
    while offset + 8 <= bfs.inode_size:
        _, name_size, data_size = struct.unpack_from("<IHH", node, offset)
        if name_size == 0:
            break
        data = offset + 8 + name_size + 3
        if name_size == 1 and node[offset + 8] == 0x13:
            if node[data:data + len(old)] != old:
                raise SystemExit("node %d is not named %r" % (block, old))
            bfs.write((block << bfs.block_shift) + data, new)
            return
        offset += 8 + name_size + 3 + data_size + 1
    raise SystemExit("node %d has no name item" % block)


def break_disk_d(disk):
    """phase0_mm is called phase0_xx in its inode and its name index entry
    is stale; the entry gone_del leads to a deleted inode, gone_out to a
    block outside the volume; big's root claims a key length one byte short.
    Returns where big's root is
    on the disk and its bytes as written, or None when it was not broken."""
    bfs = Bfs(disk)
    not_an_inode = bfs.stream_runs(bfs.root)[0][0]
    names = index_tree(bfs, "name")
    names.set_value(b"phase0_mm", not_an_inode)
    rename_inode(bfs, lookup(bfs, "phase0_mm"), b"phase0_mm", b"phase0_xx")
    # The files themselves are deleted in both cases: one that is still
    # there would keep its entry.
    for name in ("gone_del", "gone_out"):
        delete_inode(bfs, lookup(bfs, name))
    Tree(bfs, bfs.root).set_value(b"gone_out", bfs.num_blocks + 5)
    # big's root (an inner node) claims a key length one byte shorter than
    # the end of its last key. Where its length array starts must not move:
    # key_align(28 + all_key_length - 1) is key_align(28 + all_key_length)
    # unless (28 + all_key_length) % 8 is 1.
    big = Tree(bfs, lookup(bfs, "big"))
    root = big.node(big.root)
    at = bfs.disk_offset(big.block, big.root + 26)
    all_key_length = struct.unpack("<H", bfs.read(at, 2))[0]
    root_bytes = None
    if root["leaf"]:
        WARNINGS.append("D: big's root is a leaf: deletes under a damaged "
                        "parent are not tested")
    elif (28 + all_key_length) % 8 == 1:
        WARNINGS.append("D: big's root key length %d cannot be shortened "
                        "without moving its lengths: deletes under a damaged "
                        "parent are not tested" % all_key_length)
    else:
        bfs.write(at, struct.pack("<H", all_key_length - 1))
        print("D: big's root key length %d -> %d"
              % (all_key_length, all_key_length - 1))
        root_at = bfs.disk_offset(big.block, big.root)
        root_bytes = (root_at, bfs.read(root_at, big.node_size))
    print("D: phase0_mm named phase0_xx in its inode, its name entry -> %d; "
          "gone_del is deleted, gone_out is outside the volume" % not_an_inode)
    bfs.file.close()
    return root_bytes


def used_blocks(bfs, runs):
    """How many blocks of runs the block bitmap calls used, and how many
    there are. The bitmap starts at block 1; bit n of it is block n."""
    used = total = 0
    for start, length in runs:
        for block in range(start, start + length):
            byte = bfs.read(bfs.block_size + block // 8, 1)[0]
            used += byte >> (block % 8) & 1
            total += 1
    return used, total


def bitmap_bytes(disk):
    bfs = Bfs(disk)
    blocks = (bfs.num_blocks + 8 * bfs.block_size - 1) // (8 * bfs.block_size)
    data = bfs.read(bfs.block_size, blocks * bfs.block_size)
    bfs.file.close()
    return data


def stream_size(bfs, block):
    return struct.unpack_from("<q", bfs.inode(block), 208)[0]


def mark_blocks(bfs, start, length, used):
    """Writes the bits of these blocks in the block bitmap."""
    for block in range(start, start + length):
        at = bfs.block_size + block // 8
        byte = bfs.read(at, 1)[0]
        bit = 1 << (block % 8)
        bfs.write(at, bytes([byte | bit if used else byte & ~bit & 0xFF]))


def free_ranges(bfs):
    """For each allocation group its free ranges (length, first block), the
    longest first: what the allocator knows of a group after the mount."""
    blocks = bfs.num_blocks
    data = bfs.read(bfs.block_size, (blocks + 7) // 8)
    groups = []
    for first in range(0, blocks, 1 << bfs.ag_shift):
        ranges = []
        start = None
        end = min(first + (1 << bfs.ag_shift), blocks)
        for block in range(first, end):
            if data[block // 8] >> (block % 8) & 1:
                if start is not None:
                    ranges.append((block - start, start))
                    start = None
            elif start is None:
                start = block
        if start is not None:
            ranges.append((end - start, start))
        groups.append(sorted(ranges, key=lambda r: (-r[0], r[1])))
    return groups


def write_stream(bfs, block, start, length, size):
    """Gives a node one block run as its whole data."""
    run = struct.pack("<iHH", start >> bfs.ag_shift,
                      start & ((1 << bfs.ag_shift) - 1), length)
    bfs.write((block << bfs.block_shift) + 72, run + bytes(11 * 8)
              + struct.pack("<q", length << bfs.block_shift) + bytes(32)
              + struct.pack("<q", size))


def break_disk_f(disk):
    """The name index holds nothing: it is a header and one empty leaf. Its
    block lies at the start of the longest free range, and right behind it
    phase0_small's data, whose blocks are marked free. When the index grows,
    the allocator looks behind its last block, in the group's longest free
    range: as it knows that range from the mount, it starts with
    phase0_small's blocks. Only an allocator that looks at the repaired
    bitmap passes them by. Returns the size of the index and the data."""
    bfs = Bfs(disk)
    names = index_tree(bfs, "name")
    size = 2 * names.node_size
    count = (size + bfs.block_size - 1) // bfs.block_size
    small = lookup(bfs, "phase0_small")
    small_size = stream_size(bfs, small)
    small_runs = bfs.stream_runs(small)
    if len(small_runs) != 1:
        raise SystemExit("phase0_small has %d block runs" % len(small_runs))
    old, small_count = small_runs[0]

    ranges = max(free_ranges(bfs), key=lambda r: r[0][0] if r else 0)
    free, start = ranges[0]
    if free < 1024 or (len(ranges) > 1 and ranges[1][0] >= free - count):
        raise SystemExit("no free range is long enough for disk F")

    header = bytearray(bfs.read(bfs.disk_offset(names.block, 0),
                                names.node_size))
    # The number of levels, the root node, the free list, the size.
    struct.pack_into("<I", header, 8, 1)
    struct.pack_into("<qqq", header, 16, names.node_size, BPLUSTREE_NULL,
                     size)
    # The root: no neighbours, a leaf, no keys.
    leaf = struct.pack("<qqqHH", BPLUSTREE_NULL, BPLUSTREE_NULL,
                       BPLUSTREE_NULL, 0, 0)
    bfs.write(start << bfs.block_shift, bytes(header)
              + leaf.ljust(names.node_size, b"\0"))
    write_stream(bfs, names.block, start, count, size)
    mark_blocks(bfs, start, count, True)

    # The blocks both had before stay marked as used: the repair frees them.
    data = bfs.read(old << bfs.block_shift, small_count << bfs.block_shift)
    bfs.write((start + count) << bfs.block_shift, data)
    write_stream(bfs, small, start + count, small_count, small_size)

    group = free_ranges(bfs)[start >> bfs.ag_shift]
    if group[0][1] != start + count:
        raise SystemExit("phase0_small is not at the start of the longest "
                         "free range")
    print("F: the name index is empty, at block %d; phase0_small's %d blocks "
          "behind it are marked free, at the start of %d free blocks"
          % (start, small_count, group[0][0]))
    bfs.file.close()
    return size, data


def check_disk_f(disk, size_before, small_data):
    failures = []
    bfs = Bfs(disk)
    names = index_tree(bfs, "name")
    runs = bfs.stream_runs(names.block)
    size = stream_size(bfs, names.block)
    if sum(length for _, length in runs) << bfs.block_shift < size:
        failures.append("boot 3: the name index is larger than its direct "
                        "and indirect runs: not all of it was compared")
    print("F: the name index grew from %d to %d bytes, %d runs"
          % (size_before, size, len(runs)))
    if size - size_before <= 65536:
        failures.append("boot 3: the name index grew by %d bytes only: no "
                        "new blocks in the repair"
                        % (size - size_before))
    small = lookup(bfs, "phase0_small")
    small_runs = [(small, 1)] + bfs.stream_runs(small)
    for what, checked in (("the name index", [(names.block, 1)] + runs),
                          ("phase0_small", small_runs)):
        used, total = used_blocks(bfs, checked)
        if used != total:
            failures.append("boot 3: %d of %d blocks of %s are marked free "
                            "after the repair" % (total - used, total, what))
    index_blocks = {block for start, length in runs
                    for block in range(start, start + length)}
    if any(block in index_blocks for start, length in small_runs
           for block in range(start, start + length)):
        failures.append("boot 3: the name index took phase0_small's blocks")
    if bfs.read(small_runs[1][0] << bfs.block_shift, len(small_data)) \
            != small_data:
        failures.append("boot 3: phase0_small's data was written over")
    bfs.file.close()
    return failures


def break_disk_g(disk):
    """A leaf in the middle of deep says that no leaf follows it."""
    bfs = Bfs(disk)
    deep = Tree(bfs, lookup(bfs, "deep"))
    leaves = deep.leaves()
    if len(leaves) < 4:
        raise SystemExit("deep has only %d leaves" % len(leaves))
    leaf = leaves[len(leaves) // 2]
    deep.write_node_link(leaf, "right", BPLUSTREE_NULL)
    print("G: deep's leaf %d of %d has no right link"
          % (len(leaves) // 2 + 1, len(leaves)))
    bfs.file.close()


def delete_inode(bfs, block):
    """Marks an inode as Inode::Remove() does: INODE_DELETED, no longer
    INODE_IN_USE."""
    at = (block << bfs.block_shift) + 24
    flags = struct.unpack("<I", bfs.read(at, 4))[0]
    bfs.write(at, struct.pack("<I", flags & ~1 | 0x10))


def has_entry(bfs, name):
    """Whether the root folder has an entry with this name."""
    return any(name.encode() in leaf["keys"]
               for leaf in Tree(bfs, bfs.root).leaves())


def break_disk_h(disk):
    """Entries whose node cannot be opened. brokendir's stream is cut to
    nothing; keepdir, with files in it, has a broken tree header; lostdir's
    inode has no magic, but a file names it as its folder; lostfile's inode
    has no magic, and nothing belongs to it."""
    bfs = Bfs(disk)
    bfs.write((lookup(bfs, "brokendir") << bfs.block_shift) + 208,
              struct.pack("<q", 0))
    keep = lookup(bfs, "keepdir")
    bfs.write(bfs.disk_offset(keep, 0), bytes(4))
    for name in ("lostdir", "lostfile"):
        bfs.write(lookup(bfs, name) << bfs.block_shift, bytes(4))
    print("H: brokendir has size 0, keepdir (%d) has no tree header, lostdir "
          "and lostfile have no inode" % keep)
    bfs.file.close()


def check_disk_h(disk, lines):
    failures = []
    bfs = Bfs(disk)
    for name, stays in (("brokendir", True), ("keepdir", True),
                        ("lostdir", True), ("lostfile", False)):
        if has_entry(bfs, name) != stays:
            failures.append("boot 3: %s on disk H %s" % (
                name, "is gone" if stays else "is still there"))
        kept = any(line.startswith("h-repair: %s (inode = " % name)
                   and "left alone" in line for line in lines)
        if kept != stays:
            failures.append("boot 3: checkfs said %s that %s was left alone"
                            % ("not" if stays else "wrongly", name))
    bfs.file.close()
    return failures


def deep_with_free_nodes(bfs_path, copy):
    """Opens a disk whose folder deep has a list of free nodes; without one,
    the names of two leaves are deleted first. The tree is None when there is
    still no free node."""
    bfs = Bfs(copy)
    deep = Tree(bfs, lookup(bfs, "deep"))
    if deep.free == BPLUSTREE_NULL:
        keys = [key for leaf in deep.leaves()[1:3] for key in leaf["keys"]]
        bfs.file.close()
        bfs_shell(bfs_path, copy, ["rm myfs/deep/" + key.decode()
                                   for key in keys], timeout=300)
        bfs = Bfs(copy)
        deep = Tree(bfs, lookup(bfs, "deep"))
    return bfs, deep if deep.free != BPLUSTREE_NULL else None


def free_nodes(tree):
    """The nodes in the list of free nodes."""
    nodes = []
    offset = tree.free
    while offset != BPLUSTREE_NULL and offset not in nodes:
        nodes.append(offset)
        offset = tree.links(offset)[0]
    return nodes


def check_good_free_list(bfs_path, disk):
    """In the host's bfs_shell: a folder with a good list of free nodes, in
    which one entry leads outside the volume. The entry goes in one complete
    repair, the list stays."""
    failures = []
    copy = disk + ".goodlist"
    shutil.copy(disk, copy)
    bfs, deep = deep_with_free_nodes(bfs_path, copy)
    if deep is None:
        bfs.file.close()
        return ["good free list: NOT TESTED, deep has no free nodes"]
    before = free_nodes(deep)
    key = deep.leaves()[0]["keys"][-1]
    delete_inode(bfs, deep.value(key))
    deep.set_value(key, bfs.num_blocks + 5)
    bfs.file.close()

    _, text = bfs_shell(bfs_path, copy, ["checkfs"], timeout=300)
    lines = text.splitlines()
    if not any(line.startswith(key.decode() + " (inode = ")
               and "could not be opened" in line for line in lines):
        failures.append("good free list: checkfs did not report the entry")
    if any(line.startswith("deep (inode = ") for line in lines):
        failures.append("good free list: checkfs calls deep damaged")
    if "nodes checked" not in text or "Not every" in text:
        failures.append("good free list: the repair is not complete: %s"
                        % text[-400:])
    bfs = Bfs(copy)
    deep = Tree(bfs, lookup(bfs, "deep"))
    if any(key in leaf["keys"] for leaf in deep.leaves()):
        failures.append("good free list: the entry is still there")
    if not set(before) <= set(free_nodes(deep)):
        failures.append("good free list: free nodes were dropped")
    bfs.file.close()
    if not failures:
        os.remove(copy)
    return failures


def check_free_list(bfs_path, disk):
    """In the host's bfs_shell: a folder whose list of free nodes runs in a
    circle, on a volume with a block marked free that is in use. No entry of
    the folder is hidden, so the bitmap must be repaired and the list
    dropped; a second repair must find nothing."""
    failures = []
    copy = disk + ".freelist"
    shutil.copy(disk, copy)
    bfs, deep = deep_with_free_nodes(bfs_path, copy)
    if deep is None:
        bfs.file.close()
        return ["free list: NOT TESTED, deep has no free nodes"]
    deep.write_node_link({"offset": deep.free}, "left", deep.free)
    names = [leaf["keys"] for leaf in deep.leaves()]
    runs = bfs.stream_runs(lookup(bfs, "phase0_small"))
    for start, length in runs:
        mark_blocks(bfs, start, length, False)
    tree_runs = [(deep.block, 1)] + bfs.stream_runs(deep.block)
    bfs.file.close()

    _, text = bfs_shell(bfs_path, copy, ["checkfs"], timeout=300)
    if not any(line.startswith("deep (inode = ") and "invalid b+tree" in line
               for line in text.splitlines()):
        failures.append("free list: checkfs did not report deep")
    for said in ("Not every file or folder could be read",
                 "Not everything could be repaired"):
        if said in text:
            failures.append("free list: checkfs says \"%s\"" % said)
    bfs = Bfs(copy)
    deep = Tree(bfs, lookup(bfs, "deep"))
    if deep.free != BPLUSTREE_NULL:
        failures.append("free list: the damaged list is still there")
    if [leaf["keys"] for leaf in deep.leaves()] != names:
        failures.append("free list: the names in deep changed")
    for what, checked in (("phase0_small", runs), ("deep", tree_runs)):
        used, total = used_blocks(bfs, checked)
        if used != total:
            failures.append("free list: %d of %d blocks of %s are marked "
                            "free after the repair" % (total - used, total,
                                                       what))
    bfs.file.close()

    _, text = bfs_shell(bfs_path, copy, ["checkfs"], timeout=300)
    if "nodes checked" not in text or "(inode = " in text \
            or "Not every" in text:
        failures.append("free list: the second repair is not clean: %s"
                        % text[-400:])
    if not failures:
        os.remove(copy)
    return failures


def remove_key(tree, key):
    """Takes an entry out of its leaf."""
    node, index = tree.find(key)
    if not node["leaf"] or len(node["keys"]) < 2:
        raise SystemExit("cannot take %r out of its leaf" % key)
    keys = node["keys"][:index] + node["keys"][index + 1:]
    values = node["values"][:index] + node["values"][index + 1:]
    data = struct.pack("<qqqHH", node["left"], node["right"],
                       node["overflow"], len(keys), len(b"".join(keys)))
    data += b"".join(keys)
    data += bytes(-len(data) % 8)
    end = 0
    for left in keys:
        end += len(left)
        data += struct.pack("<H", end)
    data += struct.pack("<%dq" % len(values), *values)
    at = node_bytes(tree, node["offset"])[0]
    tree.bfs.write(at, data.ljust(tree.node_size, b"\0"))


def check_lost_files(bfs_path, disk):
    """In the host's bfs_shell: files that the indices know, but no folder.
    keepdir's entry is gone, as after a delete by hand of a damaged folder:
    checkfs must report it and all in it, and leave the bitmap alone, every
    time. gone_del's entry is gone and its inode deleted, only the index
    entries are left: its blocks must be freed, and nothing is reported the
    next time."""
    failures = []
    copy = disk + ".lost"
    shutil.copy(disk, copy)
    bfs = Bfs(copy)
    remove_key(Tree(bfs, bfs.root), b"keepdir")
    bfs.file.close()
    bitmap = bitmap_bytes(copy)
    for command in ("checkfs -c", "checkfs", "checkfs"):
        _, text = bfs_shell(bfs_path, copy, [command], timeout=300)
        for name in ("keepdir", "sub", "k0", "s0"):
            if not any(line.startswith("%s (inode = " % name)
                       and "left alone" in line
                       for line in text.splitlines()):
                failures.append("lost files: %s does not report %s"
                                % (command, name))
        if "Not every file or folder could be read" not in text:
            failures.append("lost files: %s calls itself complete" % command)
        if bitmap_bytes(copy) != bitmap:
            failures.append("lost files: %s changed the block bitmap"
                            % command)

    gone = disk + ".gone"
    shutil.copy(disk, gone)
    bfs = Bfs(gone)
    block = lookup(bfs, "gone_del")
    runs = [(block, 1)] + bfs.stream_runs(block)
    remove_key(Tree(bfs, bfs.root), b"gone_del")
    delete_inode(bfs, block)
    bfs.file.close()
    for number in (1, 2):
        _, text = bfs_shell(bfs_path, gone, ["checkfs"], timeout=300)
        if "left alone" in text or "Not every" in text:
            failures.append("lost files: repair %d keeps a deleted file: %s"
                            % (number, text[-400:]))
    if "nodes checked" not in text or "(inode = " in text:
        failures.append("lost files: the second repair is not clean: %s"
                        % text[-400:])
    bfs = Bfs(gone)
    used, _ = used_blocks(bfs, runs)
    if used != 0:
        failures.append("lost files: %d blocks of a deleted file are still "
                        "in use" % used)
    bfs.file.close()
    if not failures:
        os.remove(copy)
        os.remove(gone)
    return failures


def check_index_parent(bfs_path, disk):
    """In the host's bfs_shell: deletes every file named in one leaf of the
    name index, whose parent node claims a key length one byte short. The
    last key must stay, as the parent cannot lose its link to the leaf; the
    file itself is deleted, errors of an index do not stop that."""
    failures = []
    copy = disk + ".parent"
    shutil.copy(disk, copy)
    bfs = Bfs(copy)
    names = index_tree(bfs, "name")
    deep = {key for leaf in Tree(bfs, lookup(bfs, "deep")).leaves()
            for key in leaf["keys"]}
    found = None
    todo = [names.root]
    while todo and found is None:
        parent = names.node(todo.pop())
        if parent["leaf"]:
            continue
        # (28 + key length) % 8 == 1: see break_disk_d().
        key_length = len(b"".join(parent["keys"]))
        for child in parent["values"]:
            leaf = names.node(child)
            if not leaf["leaf"]:
                todo.append(child)
            elif (28 + key_length) % 8 != 1 and leaf["keys"] and all(
                    key in deep and (value >> 62) & 3 == 0
                    for key, value in zip(leaf["keys"], leaf["values"])):
                found = parent, leaf, key_length
                break
    if found is None:
        bfs.file.close()
        return ["index parent: NOT TESTED, no leaf of the name index can be "
                "emptied"]
    parent, leaf, key_length = found
    bfs.write(bfs.disk_offset(names.block, parent["offset"] + 26),
              struct.pack("<H", key_length - 1))
    before = node_bytes(names, parent["offset"])[1]
    bfs.file.close()
    _, text = bfs_shell(bfs_path, copy, [
        "rm myfs/deep/" + key.decode() for key in leaf["keys"]], timeout=300)
    bfs = Bfs(copy)
    names = index_tree(bfs, "name")
    left = {key for node in Tree(bfs, lookup(bfs, "deep")).leaves()
            for key in node["keys"]}
    if left & set(leaf["keys"]):
        failures.append("index parent: the files were not deleted: %s"
                        % text[-400:])
    after = names.node(leaf["offset"])
    if not after["leaf"] or len(after["keys"]) != 1:
        failures.append("index parent: the leaf under the damaged node was "
                        "freed (overflow link %d, %d keys)"
                        % (after["overflow"], len(after["keys"])))
    if node_bytes(names, parent["offset"])[1] != before:
        failures.append("index parent: the damaged node was changed")
    bfs.file.close()
    if not failures:
        os.remove(copy)
    return failures


def make_disk_e(bfs_path, path, some_file):
    """A volume made without indices, where d/f1 is called f9 in its
    inode."""
    with open(path, "wb") as f:
        f.truncate(64 << 20)
    run = subprocess.run([bfs_path, "--initialize", path, "noindex-vol",
                          "noindex"], capture_output=True, text=True,
                         timeout=120)
    if run.returncode != 0:
        raise SystemExit("could not make disk E: " + run.stdout + run.stderr)
    code, text = bfs_shell(bfs_path, path, [
        "mkdir myfs/d", "cp :%s myfs/d/f1" % some_file])
    if code != 0:
        raise SystemExit("could not fill disk E: " + text)
    bfs = Bfs(path)
    rename_inode(bfs, lookup(bfs, "d/f1"), b"f1", b"f9")
    print("E: no indices; d/f1 is named f9 in its inode (index node %d)"
          % bfs.indices)
    bfs.file.close()


def break_names(disk, count):
    """Points count name index entries of deep at a block that is no inode."""
    bfs = Bfs(disk)
    names = index_tree(bfs, "name")
    not_an_inode = bfs.stream_runs(bfs.root)[0][0]
    broken = 0
    for leaf in names.leaves():
        for index, key in enumerate(leaf["keys"]):
            if broken < count and key.startswith(b"n0") and len(key) == 200:
                at = bfs.disk_offset(names.block, leaf["offset"]
                                     + leaf["values_at"] + 8 * index)
                bfs.write(at, struct.pack("<q", not_an_inode))
                broken += 1
    bfs.file.close()
    print("C: %d name index entries of deep broken" % broken)
    return broken


def stock_shell(stock, disk, label):
    """Haiku's own bfs_shell must read what this driver wrote."""
    copy = disk + ".stock"
    shutil.copy(disk, copy)
    try:
        code, text = bfs_shell(stock, copy, [
            "ls myfs/deep", "query name==same", "checkfs -c"], timeout=300)
    except subprocess.TimeoutExpired:
        return ["%s: Haiku's bfs_shell hung" % label]
    finally:
        os.remove(copy)
    print("stock bfs_shell %s: exit %d" % (label, code))
    failures = []
    if code != 0:
        failures.append("%s: Haiku's bfs_shell exit %d" % (label, code))
    if "inode =" in text:
        failures.append("%s: Haiku's checkfs reports errors" % label)
    return failures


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


KERNEL = "kernel:"
# The kernel's own words when it stops: a panic, or the kernel debugger
# (debug.cpp prints "Welcome to Kernel Debugging Land..." and the prompt).
# Not "Welcome to kernel debugger output!": main.cpp prints that at every
# boot, when serial debug output starts.
STOPPED = ("PANIC", "Welcome to Kernel Debugging Land", "kdebug> ")


def kdl_type(call, text):
    """Types a line into the kernel debugger on the PS/2 keyboard."""
    keys = {" ": "spc", "\n": "ret", "-": "minus", ".": "dot"}
    for char in text + "\n":
        call("send-key", keys=[{"type": "qcode",
                                "data": keys.get(char, char)}],
             **{"hold-time": 20})
        time.sleep(0.03)


def kdl_dump(call, serial, out, label):
    """The guest hangs but the kernel runs: Alt+SysRq+D stops it in the
    kernel debugger (ps2_keyboard.cpp, debug.cpp "Keyboard Requested
    Halt."), which lists the threads; every thread that waits for a mutex
    or a rwlock, every lock holder and every running thread that is not
    an idle thread gets a backtrace. The text goes to kdl-<label>.log."""
    import re
    start = os.path.getsize(serial)
    call("send-key", keys=[{"type": "qcode", "data": "alt"},
                           {"type": "qcode", "data": "sysrq"},
                           {"type": "qcode", "data": "d"}])
    time.sleep(3)

    def read():
        with open(serial, errors="replace") as f:
            f.seek(start)
            return f.read()

    if "Kernel Debugging Land" not in read():
        return "the kernel debugger did not start (Alt+SysRq+D)"
    def command(text, timeout=30):
        """Types a command and returns its output, up to the next prompt."""
        mark = len(read())
        kdl_type(call, text)
        end = time.time() + timeout
        while time.time() < end:
            output = read()[mark:]
            if output.rstrip().endswith("kdebug>") \
                    and output.count("kdebug>") >= 1 \
                    and len(output.strip()) > len(text) + 8:
                return output
            time.sleep(0.5)
        return read()[mark:] + "\n(no prompt after %d s)\n" % timeout

    command("paging off")
    listing = command("threads", 60)
    waiting = re.findall(r"^0x[0-9a-f]+\s+(\d+)\s+\S+\s+(mutex|rwlock)\s+"
                         r"(0x[0-9a-f]+)", listing, re.M)
    running = [m.group(1) for m in re.finditer(
        r"^0x[0-9a-f]+\s+(\d+)\s+running\s.*$", listing, re.M)
        if "idle thread" not in m.group(0)]
    threads = [thread for thread, kind, lock in waiting] + running
    for kind, lock in sorted({(kind, lock) for _, kind, lock in waiting}):
        threads += re.findall(r"holder:\s+(\d+)",
                              command("%s %s" % (kind, lock)))
    done = []
    for thread in threads:
        if thread in done or thread in ("0", "-1") or len(done) >= 16:
            continue
        done.append(thread)
        command("bt %s" % thread)
    path = os.path.join(out, "kdl-%s.log" % label)
    with open(path, "w") as f:
        f.write(read())
    return "kernel debugger: %d threads wait for a lock, %d run; " \
        "backtraces in %s" % (len(waiting), len(running), path)


def last_serial_line(serial):
    """The last line of the serial log, for the report."""
    try:
        with open(serial, errors="replace") as f:
            last = ""
            for line in f:
                if line.strip():
                    last = line.strip()
            return last
    except OSError:
        return "(no serial log)"


def boot(image, disks, out, label, deadline_seconds, kill_on=None,
         kill_after=(5, 30)):
    """Boots, prints the guest's lines, returns them when it says done.
    With kill_on, QEMU is stopped like a power cut a random time after the
    guest prints that line; that counts as finished. A kill_on that starts
    with KERNEL is a text the kernel prints (any serial line holding it)."""
    serial = os.path.join(out, "serial-%s.log" % label)
    qemu_log = os.path.join(out, "qemu-%s.log" % label)
    qmp_path = os.path.join(out, "qmp.sock")
    for path in (serial, qmp_path):
        if os.path.exists(path):
            os.remove(path)
    drives = ["-drive", "file=%s,format=raw,if=ide,index=0,media=disk" % image]
    for number, disk in enumerate(disks, 1):
        drives += ["-drive", "file=%s,format=raw,if=ide,index=%d,media=disk"
                   % (disk, number)]
    qemu_errors = open(qemu_log, "w")
    qemu = subprocess.Popen([
        "qemu-system-x86_64", "-name", "R5-bfs0",
        "-machine", "pc,accel=kvm", "-cpu", "host", "-m", "2048",
        "-smp", "2", "-display", "none"] + drives + [
        "-vga", "std", "-usb", "-device", "usb-tablet",
        "-serial", "file:" + serial,
        "-qmp", "unix:%s,server,nowait" % qmp_path],
        stdout=subprocess.DEVNULL, stderr=qemu_errors)
    seen = []
    finished = False
    reason = None
    try:
        time.sleep(1)
        call = qmp(qmp_path)
        started = False
        next_enter = time.time() + 25
        deadline = time.time() + 420
        kill_at = None
        kernel_text = kill_on[len(KERNEL):] if kill_on is not None \
            and kill_on.startswith(KERNEL) else None
        while not finished:
            if time.time() >= deadline:
                reason = reason or "no \"bfs0: done\" in time (%s)" % (
                    "%d s after \"bfs0: start\"" % deadline_seconds
                    if started else "420 s, the guest never started")
                break
            if qemu.poll() is not None:
                reason = "QEMU exited with code %d" % qemu.returncode
                break
            time.sleep(0.05 if kill_on is not None else 0.5)
            try:
                with open(serial, errors="replace") as f:
                    lines = [line.strip() for line in f
                             if "bfs0:" in line
                             or any(word in line for word in STOPPED)
                             or (kernel_text and kernel_text in line)]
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
                if reason is None \
                        and any(word in line for word in STOPPED):
                    reason = "the kernel stopped: %s" % line
                    deadline = 0
                if line.endswith("bfs0: done"):
                    finished = True
                if not finished and reason is None \
                        and "bfs0: exit " in line:
                    reason = "the guest script ended early (%s); its " \
                        "last \"at\" line names the step" % line
                    deadline = 0
                if kill_on is not None and kill_at is None and (
                        line.endswith("bfs0: " + kill_on)
                        or (kernel_text and kernel_text in line)):
                    kill_at = time.time() + random.uniform(*kill_after)
            if kill_at is not None and time.time() >= kill_at:
                print("%s: QEMU killed %s" % (label, time.strftime("%X")))
                finished = True
                break
        if qemu.poll() is None and started and not finished \
                and not (reason or "").startswith(("the kernel stopped",
                                                   "the guest script")):
            try:
                print("%s: %s" % (label, kdl_dump(call, serial, out, label)))
            except (OSError, ValueError) as error:
                print("%s: no kernel debugger dump: %s" % (label, error))
        if qemu.poll() is None:
            call("quit")
    finally:
        try:
            qemu.wait(timeout=30)
        except subprocess.TimeoutExpired:
            qemu.kill()
        qemu_errors.close()
    if not finished:
        print("FAIL %s: the guest did not finish: %s" % (
            label, reason or "unknown"))
        print("  last serial line: %s" % last_serial_line(serial))
        print("  QEMU's own messages: %s" % qemu_log)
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
    stock = os.environ.get("HAIKU_STOCK_BFS_SHELL")
    if not stock or not os.path.exists(stock):
        print("set HAIKU_STOCK_BFS_SHELL to a bfs_shell built from "
              "unmodified Haiku (scripts/build-stock-bfs-shell.sh)")
        return 2
    os.makedirs(out, exist_ok=True)
    stage = os.path.join(out, "stage")
    os.makedirs(stage, exist_ok=True)
    image = os.path.join(out, "r5.image")
    disk = os.path.join(out, "bfs0.img")
    failures = FAILURES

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
        "-I" + headers + "/shared",
        # --kernel calls the private syscall (syscalls.h).
        "-I" + headers + "/system", "-I" + headers + "/system/arch/x86_64",
        "-I" + os.path.join(haiku, "headers"), "-o", rename,
        os.path.join(ROOT, "scripts/bfs-phase0-rename.cpp"), "-lbe"])
    tool = os.path.join(stage, "bfs0-tool")
    subprocess.check_call([
        find_cross_tool(haiku, "g++"), "-O2", "-o", tool,
        os.path.join(ROOT, "scripts/bfs-phase0-tool.cpp"), "-lbe"])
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
    for mode in ("broken", "grow", "repair-crash", "churn", "after-crash"):
        write_text(os.path.join(stage, "mode-" + mode), mode + "\n")
    bfs_shell(bfs_path, image, ["mkdir myfs/system/settings/launch"])
    code, text = bfs_shell(bfs_path, image, [
        "rm myfs/system/settings/launch/bfs0-test",
        "cp :%s/bfs0-job myfs/system/settings/launch/bfs0-test" % stage])
    plant(bfs_path, image, stage, [
        ("bfs0-guest", os.path.join(stage, "bfs0-guest")),
        ("bfs0-rename", rename),
        ("bfs0-tool", tool),
        ("bfs0-mode", os.path.join(stage, "mode-fill"))])

    # Boot 1: fill, and disk E.
    disk_e = os.path.join(out, "bfs0-e.img")
    make_disk_e(bfs_path, disk_e, os.path.join(stage, "bfs0-job"))
    finished, lines = boot(image, [disk, disk_e], out, "fill", 3600)
    if not finished:
        return 1
    expected_ok = ["mount ok", "mkindex-tag ok", "mkindex-n ok",
                   "small-attr ok", "long-attr ok", "check-mounted ok",
                   "check-mounted errors 0", "unmount ok", "remount ok",
                   "compare ok", "check-remounted ok",
                   "check-remounted errors 0", "unmount-2 ok",
                   "mount-renamed ok", "unmount-3 ok",
                   "mkindex-note ok", "attr-extend ok", "float-stops 0",
                   "attr-short-small ok", "attr-short-file ok", "attr-pos ok",
                   "nul-attrs ok", "dups 20000", "dups-check ok",
                   "dups-check errors 0", "dups-remove ok", "deep 1500",
                   "deep-rm-half ok", "deep-rm-quarter ok",
                   "deep-reinsert ok", "deep-readers errors 0 doubles 0",
                   "deep-stops 0", "deep left 750", "deep-check ok",
                   "deep-check errors 0", "thin-one 1", "thin-check ok",
                   "thin-check errors 0", "thin-again 101"]
    for line in expected_ok:
        if line not in lines:
            failures.append("boot 1: no \"%s\"" % line)
    if not any(line.startswith("rename-mounted 1") for line in lines):
        failures.append("boot 1: renaming a mounted volume did not fail")
    if not any(line.startswith("rename-unmounted 0 rename 0 phase0-renamed")
               for line in lines):
        failures.append("boot 1: renaming the unmounted volume failed")
    for line in lines:
        if line.startswith("dups-check seconds ") \
                and int(line.split()[-1]) >= 60:
            failures.append("boot 1: checkfs on 20000 duplicates took %s s"
                            % line.split()[-1])
        # checkfs holds the journal for the whole check, as in Haiku: a
        # write waits for the check. Printed only (dups-write-max-ms).
    if not any(line.startswith("deep-slowdir passes") and
               line.endswith("errors 0 doubles 0") for line in lines):
        failures.append("boot 1: the slow reader saw an error or a name "
                        "twice")
    if not any(line.startswith("rename-empty ") and
               not line.startswith("rename-empty 0") for line in lines):
        failures.append("boot 1: an empty volume name was accepted")
    if not any(line == "rename-utf8 0 rename 0 " + "\u20ac" * 10
               for line in lines):
        failures.append("boot 1: the long UTF-8 name was not cut to 10 "
                        "whole characters")
    if not any(line == "rename-slash 0 rename 0 a-b" for line in lines):
        failures.append("boot 1: '/' in a volume name was not replaced")
    if not any(line.startswith("rename-raw ")
               and not line.startswith("rename-raw 0")
               and line.endswith(" a-b") for line in lines):
        failures.append("boot 1: a name that does not fit was not refused "
                        "without the validation")
    # The query must end without an error and without a stop. How many of
    # the 257 numbers it finds is printed, not judged: where a NaN ends up
    # in an inner node decides which keys a search passes (Haiku's NaN
    # comparison, which this round does not change).
    if not any(line.startswith("float-query 0 ") for line in lines):
        failures.append("boot 1: the query on a float index with NaN failed")
    # The proof is the report before and a clean check after; e-ls only
    # shows the folder still lists.
    for line in ("e-mount ok", "e-repair ok", "e-check-after errors 0",
                 "e-unmount ok"):
        if line not in lines:
            failures.append("boot 1: no \"%s\" (volume without indices)"
                            % line)
    if not any(line.startswith("e-check:") and "names don't match" in line
               for line in lines):
        failures.append("boot 1: checkfs -c did not report the name of d/f1 "
                        "on the volume without indices")
    # Straight to the file system, without the add-on's checks: each name
    # is refused with B_BAD_VALUE, and the name stays.
    for case in ("empty", "long", "utf8long", "cut", "overlong",
                 "surrogate"):
        line = [line for line in lines
                if line.startswith("rename-k-%s " % case)]
        expected = "rename-k-%s 1 rename %d phase0" % (case, B_BAD_VALUE)
        if case == "empty":
            # The kernel's own check_volume_name() may refuse it first.
            good = line and line[0].startswith("rename-k-empty 1 rename -") \
                and line[0].endswith(" phase0")
        else:
            good = line and line[0] == expected
        if not good:
            failures.append("boot 1: the file system did not refuse the "
                            "%s name: %s" % (case, line))
    # unlinked-open (what a query finds while the file is open) is printed
    # only: a query may skip a node that has no path any more.
    for line in ("dupr 140 140", "unlinked-check errors 0",
                 "unlinked-closed errors 0", "unlinked-query 0"):
        if line not in lines:
            failures.append("boot 1: no \"%s\"" % line)
    failures += fill_results(disk)
    failures += stock_shell(stock, disk, "after boot 1")

    # Break two copies.
    disk_a = os.path.join(out, "bfs0-a.img")
    disk_b = os.path.join(out, "bfs0-b.img")
    shutil.copy(disk, disk_a)
    shutil.copy(disk, disk_b)
    break_disk_a(disk_a)
    b_broken = break_disk_b(disk_b)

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
    write_text(os.path.join(stage, "bfs0-dupname"),
               b_broken["dupname"] + "\n")
    # Where disk B's block bitmap lies, in 512-byte sectors (from block 1):
    # the guest compares it before and after a repair run.
    bfs = Bfs(disk_b)
    bitmap_blocks = (bfs.num_blocks + 8 * bfs.block_size - 1) \
        // (8 * bfs.block_size)
    write_text(os.path.join(stage, "bfs0-bitmap"), "%d %d\n" % (
        bfs.block_size // 512, bitmap_blocks * bfs.block_size // 512))
    bfs.file.close()
    plant(bfs_path, image, stage, [
        ("bfs0-mode", os.path.join(stage, "mode-broken")),
        ("bfs0-dupname", os.path.join(stage, "bfs0-dupname")),
        ("bfs0-bitmap", os.path.join(stage, "bfs0-bitmap"))])
    disk_d = os.path.join(out, "bfs0-d.img")
    shutil.copy(disk, disk_d)
    d_root = break_disk_d(disk_d)
    finished, lines = boot(image, [disk_a, disk_b, disk_d], out, "broken",
                           900)
    if not finished:
        return 1
    if "b done" not in lines:
        failures.append("boot 2: disk B did not finish")
    # The kernel's own answers: B_NOT_ALLOWED for a volume that was not
    # cleanly unmounted, B_BUSY for a mounted one; the name stays.
    for label, code in (("b-rename-dirty", -2147483633),
                        ("b-rename-mounted", -2147483634)):
        if not any(line.startswith("%s 1 rename %d phase0-renamed"
                                   % (label, code)) for line in lines):
            failures.append("boot 2: %s was not refused by the file "
                            "system" % label)
    if "b-other-create ok" not in lines:
        failures.append("boot 2: no \"b-other-create ok\"")
    # Deliberately an error: readdir returns B_BAD_DATA for the batch that
    # meets the broken key, as in Haiku, rather than a short list that
    # looks complete. It must end, though.
    if "b-badkey-ls 0" in lines \
            or not any(line.startswith("b-badkey-ls ") for line in lines):
        failures.append("boot 2: listing badkey did not end with an error")
    if "b-badkey-create 0" in lines \
            or not any(line.startswith("b-badkey-create ") for line in lines):
        failures.append("boot 2: a file was created in a folder whose key "
                        "runs past its node")

    def section(label):
        return " ".join(line for line in lines if line.startswith(label + ":"))

    check_before = section("a-check")
    after = section("a-check-after")
    for text in ("missing from an index", "index holds entries",
                 "damaged attribute in the inode"):
        if text not in check_before:
            failures.append("boot 2: checkfs -c did not report \"%s\"" % text)
        if text in after:
            failures.append("boot 2: \"%s\" is still there after the "
                            "repair" % text)
    # The free list that starts at a live duplicate node is dropped; the
    # node keeps its values. Moving thin, whose tree leads back to its
    # root, fails at once. Removing a value next to a duplicate node with
    # a bad count is refused before anything changes.
    for line in ("b-free-dup 150", "b-cycle-stays 1 0"):
        if line not in lines:
            failures.append("boot 2: no \"%s\"" % line)
    cycle = [line.split() for line in lines if line.startswith("b-cycle-mv ")]
    if not cycle or len(cycle[0]) != 6 or cycle[0][1] == "0" \
            or not cycle[0][3].isdigit() or int(cycle[0][3]) > 30 \
            or not cycle[0][5].isdigit() or int(cycle[0][5]) < 1:
        failures.append("boot 2: moving thin did not fail at once on its "
                        "circle: %s" % cycle)
    parents = [line.split() for line in lines
               if line.startswith("b-parents-mv ")]
    if not parents or len(parents[0]) != 6 or parents[0][1] == "0" \
            or not parents[0][3].isdigit() or int(parents[0][3]) > 30 \
            or not parents[0][5].isdigit() or int(parents[0][5]) < 1:
        failures.append("boot 2: a move into a folder whose parents lead "
                        "in a circle did not stop: %s" % parents)
    # A broken folder must not end the check: badkey and big come after the
    # broken indices, and a run that stops there never looks at them.
    for label in ("b-check", "b-repair"):
        if "%s through yes" % label not in lines:
            failures.append("boot 2: %s on disk B stopped before it saw "
                            "every file (\"CheckVisitor didn't run "
                            "through\")" % label)
        # badkey's and big's trees cannot be walked to their end: both are
        # reported, and the walk goes on past them.
        for name in ("badkey", "big"):
            if not any(line.startswith("%s: %s (inode = " % (label, name))
                       and "invalid b+tree" in line for line in lines):
                failures.append("boot 2: %s did not report %s's tree"
                                % (label, name))
    # A repair run that could not see every file must not write the block
    # bitmap: it would free the blocks of the files it did not see.
    if "b-bitmap-same ok" not in lines:
        failures.append("boot 2: the repair run changed disk B's block "
                        "bitmap although folders could not be read")
    refused = [line.split()[1] for line in lines
               if line.startswith("b-dup-refused ")]
    if not refused or not refused[0].isdigit() or int(refused[0]) < 2:
        failures.append("boot 2: the bad duplicate count was not refused: %s"
                        % refused)
    bfs = Bfs(disk_b)
    tags = index_tree(bfs, "phase0_tag")
    if tags.free != BPLUSTREE_NULL:
        failures.append("boot 2: phase0_tag's free list was not dropped "
                        "(%d)" % tags.free)
    for what, (at, kept) in b_broken["keep"].items():
        if bfs.read(at, len(kept)) != kept:
            failures.append("boot 2: %s on disk B was changed" % what)
    bfs.file.close()
    for line in ("a-mount-ro ok", "a-ro-unchanged ok", "b-free-keeps ok",
                 "b-free-new 100"):
        if line not in lines:
            failures.append("boot 2: no \"%s\"" % line)
    if "invalid b+tree" not in check_before:
        failures.append("boot 2: checkfs -c did not report the broken "
                        "phase0_n tree")
    for line in ("a-note-before 1", "a-note-after 0", "a-n-after 201"):
        if line not in lines:
            failures.append("boot 2: no \"%s\"" % line)
    if "missing from an index" not in section("a-ro"):
        failures.append("boot 2: checkfs on the read-only mount did not "
                        "report")
    for label in ("b-query-root", "b-query-chain"):
        if not any(line.startswith(label + " ") for line in lines):
            failures.append("boot 2: %s did not end" % label)
    nul = [line for line in lines if line.startswith("a-nul-listattr")]
    if not nul or "keepme" not in nul[0] or "nulname" in nul[0]:
        failures.append("boot 2: the attribute after the bad name was not "
                        "kept, or the bad one not removed: %s" % nul)
    if "a-check-after errors 0" not in lines:
        failures.append("boot 2: checkfs -c after the repair is not clean")
    if not any(line.startswith("a-query-after 0") and "phase0_m" in line
               for line in lines):
        failures.append("boot 2: the query does not find phase0_m after "
                        "the repair")
    failures += stock_shell(stock, disk_a, "after the disk A repair")
    for line in ("d-mount ok", "d-mm-before 0", "d-repair ok",
                 "d-check-after errors 0", "d-not-repaired 0", "d-mm-after 1",
                 "d-xx-after 0", "d-merge-check errors 0", "d-unmount ok"):
        if line not in lines:
            failures.append("boot 2: no \"%s\" (disk D)" % line)
    # Every delete that went through left the folder: 200 files before.
    merge = {line.split()[0]: int(line.split()[1]) for line in lines
             if line.startswith(("d-merge-removed ", "d-merge-left "))
             and len(line.split()) == 2 and line.split()[1].isdigit()}
    if merge.get("d-merge-removed", 0) < 60 or merge.get("d-merge-removed", 0) \
            + merge.get("d-merge-left", 0) != 200:
        failures.append("boot 2: deletes under big's damaged root: %s" % merge)
    # A leaf below a quarter full proves a merge was due, so _MergeLeaf()
    # reached the check of the damaged root (and the root is unchanged).
    if d_root is not None:
        bfs = Bfs(disk_d)
        big = Tree(bfs, lookup(bfs, "big"))
        used = [((28 + len(b"".join(leaf["keys"])) + 7) & ~7)
                + 10 * len(leaf["keys"]) for leaf in big.leaves()]
        bfs.file.close()
        print("D: big's leaves use %s bytes" % used)
        if not used or min(used) >= big.node_size // 4:
            failures.append("boot 2: no leaf of big on disk D is below a "
                            "quarter full: no merge was due")
    # The damaged root of big must be exactly as the host wrote it: every
    # merge under it was skipped and every delete that would change it was
    # refused.
    if d_root is not None:
        at, root_bytes = d_root
        with open(disk_d, "rb") as f:
            f.seek(at)
            if f.read(len(root_bytes)) != root_bytes:
                failures.append("boot 2: big's damaged root on disk D was "
                                "changed")
    bfs = Bfs(disk_d)
    for name in ("gone_del", "gone_out"):
        if not any(line.startswith("d-check: %s (inode = " % name)
                   and "could not be opened" in line for line in lines):
            failures.append("boot 2: checkfs -c did not report %s" % name)
        if has_entry(bfs, name):
            failures.append("boot 2: the repair left the entry %s" % name)
    bfs.file.close()
    if "names don't match" not in section("d-check"):
        failures.append("boot 2: checkfs -c did not report phase0_mm's name")

    # Which repairs were whole: B has folders that cannot be read, the
    # others can be repaired in one run.
    for line in ("b-check incomplete yes", "b-repair incomplete yes",
                 "a-repair ok", "a-repair incomplete no",
                 "a-repair unrepaired no", "d-repair incomplete no",
                 "d-repair unrepaired no"):
        if line not in lines:
            failures.append("boot 2: no \"%s\"" % line)
    if not any(line.startswith("b-repair fail ") for line in lines):
        failures.append("boot 2: checkfs ended without an error although it "
                        "left disk B's block bitmap unrepaired")

    # Boot 3: grow.
    disk_f = os.path.join(out, "bfs0-f.img")
    disk_g = os.path.join(out, "bfs0-g.img")
    shutil.copy(disk, disk_f)
    shutil.copy(disk, disk_g)
    disk_h = os.path.join(out, "bfs0-h.img")
    shutil.copy(disk, disk_h)
    break_disk_h(disk_h)
    h_bitmap = bitmap_bytes(disk_h)
    f_size, f_data = break_disk_f(disk_f)
    break_disk_g(disk_g)
    g_bitmap = bitmap_bytes(disk_g)
    plant(bfs_path, image, stage, [
        ("bfs0-mode", os.path.join(stage, "mode-grow"))])
    finished, lines = boot(image, [disk_f, disk_g, disk_h], out, "grow",
                           900)
    if not finished:
        return 1
    for line in ("f-mount ok", "f-query 0", "f-repair ok",
                 "f-repair incomplete no", "f-repair unrepaired no",
                 "f-check-after ok", "f-check-after errors 0",
                 "f-deep 750", "f-small small",
                 "f-unmount ok", "g-mount ok", "g-check ok",
                 "g-check incomplete yes", "g-repair incomplete yes",
                 "g-unmount ok", "h-mount ok", "h-check ok",
                 "h-check incomplete yes", "h-repair incomplete yes",
                 "h-unmount ok"):
        if line not in lines:
            failures.append("boot 3: no \"%s\"" % line)
    # Every file with such a name, against what the name index finds.
    names = [line.split()[1:] for line in lines
             if line.startswith("f-names ")]
    if not names or len(names[0]) != 2 or names[0][0] != names[0][1] \
            or not names[0][0].isdigit() or int(names[0][0]) < 750:
        failures.append("boot 3: the name index and the files of disk F "
                        "disagree: %s" % names)
    if not any(line.startswith("g-repair fail ") for line in lines):
        failures.append("boot 3: checkfs ended without an error although it "
                        "did not see every file of disk G")
    failures += check_disk_f(disk_f, f_size, f_data)
    failures += stock_shell(stock, disk_f, "after the disk F repair")
    if bitmap_bytes(disk_g) != g_bitmap:
        failures.append("boot 3: the repair changed disk G's block bitmap "
                        "although it did not see every file")

    if bitmap_bytes(disk_h) != h_bitmap:
        failures.append("boot 3: the repair changed disk H's block bitmap: "
                        "files in the damaged folders lost their blocks")
    if not any(line.startswith("h-repair fail ") for line in lines):
        failures.append("boot 3: checkfs ended without an error although "
                        "disk H has damaged folders")
    failures += check_disk_h(disk_h, lines)

    # Without a boot, in the host's bfs_shell: the same BFS code.
    failures += check_free_list(bfs_path, disk)
    failures += check_good_free_list(bfs_path, disk)
    failures += check_index_parent(bfs_path, disk)
    failures += check_lost_files(bfs_path, disk)

    # Crash boots.
    disk_c = os.path.join(out, "bfs0-c.img")
    shutil.copy(disk, disk_c)
    broken = break_names(disk_c, 300)
    # Killed as soon as the line is seen (the host looks every 50 ms).
    rounds = [("repair-crash", KERNEL + "entries name a node that is gone",
               (0, 0))]
    rounds += [("churn", "churn running", (5, 30))] * int(
        os.environ.get("BFS0_CRASH_ROUNDS", "3"))
    stopped = False
    for number, (mode, kill_on, kill_after) in enumerate(rounds, 1):
        label = "crash%d-%s" % (number, mode)
        # checkfs holds the journal for the whole check, so its removals
        # reach the disk together (when the check ends or the log fills);
        # a kill before that loses them all. Any count from 0 to all of
        # them is a whole result; the kill must come before the repair
        # ended, and the trees must be whole after the replay.
        for attempt in (1,):
            plant(bfs_path, image, stage, [
                ("bfs0-mode", os.path.join(stage, "mode-" + mode))])
            finished, lines = boot(image, [disk_c], out, label, 900,
                                   kill_on=kill_on, kill_after=kill_after)
            if not finished:
                failures.append("%s: the guest did not get going" % label)
                stopped = True
                break
            if mode == "repair-crash" and any(
                    line.startswith("repair finished") for line in lines):
                failures.append("%s: the repair ended before the kill"
                                % label)
            plant(bfs_path, image, stage, [
                ("bfs0-mode", os.path.join(stage, "mode-after-crash"))])
            finished, lines = boot(image, [disk_c], out, label + "-after",
                                   900)
            if not finished:
                failures.append("%s: the boot after the crash did not finish"
                                % label)
                stopped = True
                break
            if mode == "repair-crash":
                stale = [line.split()[1] for line in lines
                         if line.startswith("c-stale ")
                         and len(line.split()) == 2]
                stale = int(stale[0]) if stale and stale[0].isdigit() \
                    else -1
                print("%s: %d of %d entries still stale after the crash"
                      % (label, stale, broken))
                if not 0 <= stale <= broken:
                    failures.append("%s: no stale count after the crash"
                                    % label)
        if stopped:
            break
        for line in ("c-mount ok", "c-check-after errors 0", "c-unmount ok"):
            if line not in lines:
                failures.append("%s: no \"%s\"" % (label, line))
        # The log replay keeps every transaction whole: a tree is never
        # half changed. After a churn crash nothing at all is wrong, and
        # every file in churn is in the name index (the query also finds
        # the folders c and churn).
        if "invalid b+tree" in " ".join(line for line in lines
                                         if line.startswith("c-check:")):
            failures.append("%s: a B+tree is broken after the crash" % label)
        if mode == "churn":
            if "c-check errors 0" not in lines:
                failures.append("%s: checkfs -c after the crash is not "
                                "clean" % label)
            numbers = {line.split()[0]: line.split()[1] for line in lines
                       if line.startswith(("c-churn-ls ", "c-churn-query "))}
            if not numbers or int(numbers.get("c-churn-query", -1)) \
                    != int(numbers.get("c-churn-ls", -9)) + 2:
                failures.append("%s: the name index and the folder disagree: "
                                "%s" % (label, numbers))
        counts = {line.split()[0]: int(line.split()[1]) for line in lines
                  if line.split()[0] in ("c-deep", "c-query", "c-query-after")
                  and len(line.split()) == 2}
        print("%s: %s" % (label, counts))
        # deep holds 750 names, all in the name index; the repair crash
        # broke up to 300 of them, so at least 450 must still be found,
        # never an emptied index.
        if counts.get("c-query", 0) < counts.get("c-deep", 750) - broken:
            failures.append("%s: the name index lost entries: %s"
                            % (label, counts))
        if counts.get("c-query-after", 0) < counts.get("c-deep", 750):
            failures.append("%s: after the repair the name index misses "
                            "files: %s" % (label, counts))
    failures += stock_shell(stock, disk_c, "after the crash boots")

    for warning in WARNINGS:
        print("WARN", warning)
    if failures:
        # The disks stay in OUT for a look at what went wrong.
        for failure in failures:
            print("FAIL", failure)
        return 1
    os.remove(image)
    for path in (disk, disk_a, disk_b, disk_c, disk_d,
                 disk_e, disk_f, disk_g, disk_h):
        os.remove(path)
    print("bfs-phase0-test: passed")
    return 0


def run():
    """main(), but a set-up step that cannot find what it expects on a disk
    (SystemExit with a text) is reported as BROKEN, with the failures
    found before it; the disks stay in OUT."""
    try:
        return main()
    except SystemExit as error:
        if not isinstance(error.code, str):
            raise
        for warning in WARNINGS:
            print("WARN", warning)
        for failure in FAILURES:
            print("FAIL", failure)
        print("BROKEN set-up: %s" % error.code)
        return 1


if __name__ == "__main__":
    raise SystemExit(run())
