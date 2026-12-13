#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Print a fingerprint of everything a package is built from (#4968).

build_haiku_package calls this before it builds a package. jam marks the
package scripts Always, so it runs build_haiku_package for every package on
every build; when this fingerprint is the one of the last build, the package
is left as it is.

    r5_package_inputs.py <attributes dir> <inputs list> <file>...

<file>... are hashed whole: build_haiku_package, the package info, the four
package scripts and the build tools. A <file> written as sorted:<path> is
hashed by its sorted lines: jam -j appends the lines of the make-dirs,
copy-files and extract-files scripts in an order that changes from build
to build (the symlinks of haiku_devel's develop/lib, for example), and that
order alone repacked haiku and haiku_devel on every build. A line that
copies over another is rare, and jam already runs those in either order.
<inputs list> has one path per line, the sources the scripts copy or
extract; a folder counts with everything under it. A path is hashed with its
content, its permission bits and its attributes: with
emulated attributes (HAIKU_HOST_USE_XATTR_REF) those are the files in
<attributes dir>/<the file's user.haiku.id>, else the user.haiku.*
extended attributes themselves. A missing path is printed as missing, so
it counts too. The output is only compared with the one of the last build.
"""

import hashlib
import os
import stat
import sys


def file_digest(path):
	h = hashlib.sha1()
	with open(path, "rb") as f:
		for block in iter(lambda: f.read(1 << 20), b""):
			h.update(block)
	return h.hexdigest()


def sorted_lines_digest(path):
	with open(path, "rb") as f:
		lines = sorted(f.read().splitlines())
	return hashlib.sha1(b"\n".join(lines)).hexdigest()


def attribute_lines(path, attributes_dir):
	lines = []
	try:
		names = sorted(os.listxattr(path, follow_symlinks=False))
	except OSError:
		names = []
	node_id = None
	for name in names:
		if not name.startswith("user.haiku."):
			continue
		try:
			value = os.getxattr(path, name, follow_symlinks=False)
		except OSError:
			continue
		if name == "user.haiku.id":
			node_id = value.decode("ascii", "replace")
		else:
			lines.append(f"  xattr {name} {hashlib.sha1(value).hexdigest()}")
	if node_id is None and os.path.islink(path):
		# fs_attr_generic.cpp: a symlink cannot carry the id.
		node_id = f"symlink-{os.lstat(path).st_ino}"
	if node_id:
		directory = os.path.join(attributes_dir, node_id)
		if os.path.isdir(directory):
			for name in sorted(os.listdir(directory)):
				attribute = os.path.join(directory, name)
				if os.path.isfile(attribute):
					lines.append(f"  attr {name} {file_digest(attribute)}")
	return lines


def mode_text(path):
	return "%04o" % stat.S_IMODE(os.lstat(path).st_mode)


def entry_lines(path, attributes_dir):
	# The permission bits count too: the package keeps them, so a change of
	# mode alone (a script made executable) must build the package again.
	if os.path.islink(path):
		lines = [f"link {path} {os.readlink(path)}"]
	elif os.path.isfile(path):
		lines = [f"file {path} {mode_text(path)} {os.path.getsize(path)} "
			f"{file_digest(path)}"]
	elif os.path.isdir(path):
		lines = [f"dir {path} {mode_text(path)}"]
	elif os.path.exists(path):
		lines = [f"other {path} {mode_text(path)}"]
	else:
		return [f"missing {path}"]
	return lines + attribute_lines(path, attributes_dir)


def tree_lines(path, attributes_dir):
	lines = entry_lines(path, attributes_dir)
	if os.path.isdir(path) and not os.path.islink(path):
		for root, dirs, files in os.walk(path):
			dirs.sort()
			for name in dirs + sorted(files):
				lines += entry_lines(os.path.join(root, name), attributes_dir)
	return lines


def main():
	if len(sys.argv) < 3:
		print(__doc__.strip().splitlines()[0], file=sys.stderr)
		return 2
	attributes_dir, inputs_list = sys.argv[1], sys.argv[2]
	out = []
	for path in sys.argv[3:]:
		if path.startswith("sorted:"):
			path = path[len("sorted:"):]
			if os.path.isfile(path):
				out.append(f"sorted {path} {sorted_lines_digest(path)}")
			else:
				out.append(f"missing {path}")
			continue
		out += entry_lines(path, attributes_dir)
	with open(inputs_list, encoding="utf-8", errors="surrogateescape") as f:
		inputs = sorted(set(line.rstrip("\n") for line in f if line.strip()))
	for path in inputs:
		out += tree_lines(path, attributes_dir)
	sys.stdout.write("\n".join(out) + "\n")
	return 0


if __name__ == "__main__":
	sys.exit(main())
