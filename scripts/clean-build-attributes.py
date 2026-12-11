#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Remove stale entries from the Haiku build tree's attribute store (#5286).
#
#   clean-build-attributes.py <haiku-tree> [--dry-run] [--grace-minutes N]
#
# On a Linux host the build tools keep BeOS attributes in
# generated.<arch>/attributes (HAIKU_BUILD_ATTRIBUTES_DIR), one directory per
# file. With HAIKU_HOST_USE_XATTR_REF=1 (the WSL tree) that directory is named
# after a random 32-digit hex id which libroot_build stores on the file itself
# as the xattr "user.haiku.id"; a symlink cannot carry the xattr and uses
# "symlink-<inode>" instead (src/build/libroot/fs_attr_generic.cpp,
# get_id_attribute() and get_attribute_dir_path_needed()). When a tool writes a
# new file in place of an old one, the new file gets a new id and the old
# directory stays behind for ever.
#
# This script reads the id of every file, directory and symlink in the tree
# and in the work folders of the builds that run the tree's host tools
# (xres, mimeset, rc, package create, ...) on their own files: every folder
# next to the tree (~/r5os/mesa-build, servo-build, haiku-cross-x86_64,
# lead-jx, x1-channel, ...), ~/r5-wpa-build, ~/r5-wpa-src and
# /tmp/r5-gpu-pkg, those that exist. --extra-root replaces that list.
# The attribute store and every .git are left out. An entry is removed only
# when
#   - its name is such an id or symlink id,
#   - no file, directory or symlink in those places carries it, and
#   - it was last changed more than --grace-minutes ago (default 120), a
#     second guard for a build that tags files somewhere else.
# Any other name (for example "_no_attributes_") is kept. It stops without
# removing anything if the tree uses another attribute mode, if a directory
# of the tree or of a work folder cannot be read, or if it finds no id. Run
# it only while holding the build lock (build-lock.sh), after a successful
# build.

import argparse
import errno
import os
import re
import shutil
import stat
import sys
import time

ID_XATTR = "user.haiku.id"
HEX_ID = re.compile(r"^[0-9a-f]{32}$")
SYMLINK_ID = re.compile(r"^symlink-[0-9]+$")


def log(text):
	print("clean-build-attributes: " + text, flush=True)


def build_config(generated):
	"""Returns the jam variables of generated/build/BuildConfig we need."""
	values = {}
	path = os.path.join(generated, "build", "BuildConfig")
	pattern = re.compile(r'^\s*(HAIKU_HOST_USE_XATTR(?:_REF)?|'
		r'HAIKU_BUILD_ATTRIBUTES_DIR)\s*\?=\s*"([^"]*)"\s*;')
	with open(path, encoding="utf-8", errors="replace") as config:
		for line in config:
			match = pattern.match(line)
			if match:
				values[match.group(1)] = match.group(2)
	return values


class ReadError(Exception):
	pass


def collect_ids(root, skip, ids, symlink_inodes, counts):
	"""Walks root without following symlinks or leaving its file system."""
	root_dev = os.lstat(root).st_dev
	stack = [root]
	while stack:
		directory = stack.pop()
		try:
			entries = list(os.scandir(directory))
		except OSError as error:
			raise ReadError("cannot read %s: %s" % (directory, error))
		for entry in entries:
			path = entry.path
			if path in skip or entry.name == ".git":
				continue
			try:
				if entry.is_symlink():
					symlink_inodes.add(entry.inode())
					counts["symlinks"] += 1
					continue
				is_dir = entry.is_dir(follow_symlinks=False)
				if is_dir and entry.stat(follow_symlinks=False).st_dev != root_dev:
					continue
			except FileNotFoundError:
				continue
			try:
				value = os.getxattr(path, ID_XATTR, follow_symlinks=False)
				ids.add(value.decode("ascii", "replace"))
			except OSError as error:
				if error.errno == errno.ENOENT:
					continue
				if error.errno not in (errno.ENODATA, errno.ENOTSUP):
					raise ReadError("cannot read the id of %s: %s"
						% (path, error))
			counts["files"] += 1
			if is_dir:
				stack.append(path)


def extra_roots(tree, given):
	"""The work folders to read besides the tree, without the tree itself."""
	if given is not None:
		candidates = given
	else:
		parent = os.path.dirname(tree)
		candidates = [entry.path for entry in os.scandir(parent)
			if entry.is_dir(follow_symlinks=False)]
		home = os.path.expanduser("~")
		candidates += [os.path.join(home, "r5-wpa-build"),
			os.path.join(home, "r5-wpa-src"), "/tmp/r5-gpu-pkg"]
	roots = []
	for candidate in sorted(candidates):
		path = os.path.realpath(candidate)
		if given is None and not os.path.isdir(path):
			continue
		if path == tree or path.startswith(tree + os.sep) or path in roots:
			continue
		roots.append(path)
	return roots


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("tree", help="the Haiku tree, e.g. ~/r5os/haiku")
	parser.add_argument("--generated", default="generated.x86_64",
		help="output directory inside the tree (default generated.x86_64)")
	parser.add_argument("--extra-root", action="append", metavar="DIR",
		help="a work folder to read ids from as well; may be repeated; "
		"replaces the default list")
	parser.add_argument("--grace-minutes", type=float, default=120)
	parser.add_argument("--dry-run", action="store_true",
		help="count only, remove nothing")
	args = parser.parse_args()

	tree = os.path.realpath(args.tree)
	generated = os.path.join(tree, args.generated)
	try:
		config = build_config(generated)
	except OSError as error:
		log("no BuildConfig (%s), nothing to do" % error)
		return 0
	if (config.get("HAIKU_HOST_USE_XATTR") != "0"
			or config.get("HAIKU_HOST_USE_XATTR_REF") != "1"):
		log("this tree does not keep attributes by id, nothing to do")
		return 0
	store = os.path.realpath(config.get("HAIKU_BUILD_ATTRIBUTES_DIR")
		or os.path.join(generated, "attributes"))
	if not os.path.isdir(store):
		log("no attribute store at %s, nothing to do" % store)
		return 0
	if os.path.dirname(store) != os.path.realpath(generated):
		log("unexpected attribute store %s, stopping" % store)
		return 1

	started = time.monotonic()
	ids = set()
	symlink_inodes = set()
	counts = {"files": 0, "symlinks": 0}
	skip = {store}
	roots = [tree] + extra_roots(tree, args.extra_root)
	try:
		for root in roots:
			root_started = time.monotonic()
			before = len(ids)
			collect_ids(root, skip, ids, symlink_inodes, counts)
			log("read %s: %d ids (%.1f s)" % (root, len(ids) - before,
				time.monotonic() - root_started))
	except (ReadError, OSError) as error:
		log("%s; nothing removed" % error)
		return 1
	if not ids:
		log("no file in %s carries an id; nothing removed" % tree)
		return 1
	walked = time.monotonic() - started

	cutoff = time.time() - args.grace_minutes * 60
	total = kept_young = kept_other = removed = failed = 0
	with os.scandir(store) as entries:
		for entry in entries:
			total += 1
			name = entry.name
			if HEX_ID.match(name):
				if name in ids:
					continue
			elif SYMLINK_ID.match(name):
				if int(name[len("symlink-"):]) in symlink_inodes:
					continue
			else:
				kept_other += 1
				continue
			try:
				info = entry.stat(follow_symlinks=False)
			except FileNotFoundError:
				continue
			if not stat.S_ISDIR(info.st_mode):
				kept_other += 1
				continue
			if info.st_mtime > cutoff:
				kept_young += 1
				continue
			if args.dry_run:
				removed += 1
				continue
			try:
				shutil.rmtree(entry.path)
				removed += 1
			except OSError as error:
				failed += 1
				if failed <= 5:
					log("cannot remove %s: %s" % (entry.path, error))

	log("%d entries, %d ids on %d files, %s %d stale, kept %d newer than "
		"%g min and %d other, %d failed (%.1f s walk, %.1f s total)"
		% (total, len(ids), counts["files"],
			"would remove" if args.dry_run else "removed", removed,
			kept_young, args.grace_minutes, kept_other, failed, walked,
			time.monotonic() - started))
	return 1 if failed else 0


if __name__ == "__main__":
	sys.exit(main())
