#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Helper of tree-owner.sh for the shared WSL Haiku tree.
#
#   tree_owner_status.py seal <state> <tree>
#       Records the tree as jam sees it in <state>/hashes: SHA-1 and
#       modification time of every path an apply wrote (<state>/files) and
#       of every path git sees as changed or untracked. tree-owner.sh end
#       seals after an apply, jam-r5-raw.sh seals again right before jam,
#       after the files it writes itself.
#
#   tree_owner_status.py check <state> <tree>
#       Compares the tree with that record and writes each path that
#       differs to <state>/foreign: a recorded path whose content is not
#       the recorded one or that is gone, and a changed path with no
#       record. Something changed the tree outside build-locked.sh (a copy
#       by hand, a jam without apply-overlay.sh), so the objects jam built
#       may come from content the record does not name. tree-owner.sh begin
#       then puts those paths back and drops the record.

import hashlib
import os
import subprocess
import sys


# The digest of a path recorded as gone (a tracked file an apply deleted).
GONE = "-"


def changed_paths():
	out = subprocess.run(["git", "status", "--porcelain=v1", "-z", "-uall"],
		check=True, capture_output=True).stdout
	entries = out.decode("utf-8", "surrogateescape").split("\0")
	paths = set()
	i = 0
	while i < len(entries):
		entry = entries[i]
		i += 1
		if len(entry) < 4:
			continue
		paths.add(entry[3:])
		# A rename or copy has the old path as the next field.
		if entry[0] in "RC":
			i += 1
	return paths


def sha1(path):
	h = hashlib.sha1()
	with open(path, "rb") as f:
		for block in iter(lambda: f.read(1 << 20), b""):
			h.update(block)
	return h.hexdigest()


def usable(path):
	return path and "\t" not in path and "\n" not in path \
		and not os.path.islink(path) and os.path.isfile(path)


def seal(state):
	paths = changed_paths()
	try:
		with open(os.path.join(state, "files"), encoding="utf-8") as f:
			paths |= {line.rstrip("\n") for line in f}
	except FileNotFoundError:
		pass
	out = os.path.join(state, "hashes")
	with open(out + ".tmp", "w", encoding="utf-8") as o:
		for path in sorted(paths):
			if usable(path):
				o.write(f"{sha1(path)}\t{os.stat(path).st_mtime_ns}\t{path}\n")
			elif path and "\t" not in path and "\n" not in path \
					and not os.path.lexists(path):
				# A tracked file an apply removed: recorded as gone, so
				# check does not take the deletion for a change from outside.
				o.write(f"{GONE}\t0\t{path}\n")
	os.replace(out + ".tmp", out)


def check(state):
	recorded = {}
	with open(os.path.join(state, "hashes"), encoding="utf-8") as f:
		for line in f:
			digest, _mtime, path = line.rstrip("\n").split("\t", 2)
			recorded[path] = digest
	foreign = []
	for path, digest in recorded.items():
		if digest == GONE:
			if os.path.lexists(path):
				foreign.append(path)
		elif not usable(path) or sha1(path) != digest:
			foreign.append(path)
	for path in changed_paths():
		if path not in recorded:
			foreign.append(path)
	target = os.path.join(state, "foreign")
	if foreign:
		with open(target, "w", encoding="utf-8") as o:
			for path in sorted(foreign):
				o.write(path + "\n")
	elif os.path.exists(target):
		os.remove(target)


def main():
	if len(sys.argv) != 4 or sys.argv[1] not in ("seal", "check"):
		print("usage: tree_owner_status.py seal|check <state> <tree>",
			file=sys.stderr)
		return 2
	state = os.path.abspath(sys.argv[2])
	os.chdir(sys.argv[3])
	if sys.argv[1] == "seal":
		seal(state)
	else:
		check(state)
	return 0


if __name__ == "__main__":
	sys.exit(main())
