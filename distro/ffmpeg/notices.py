#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The licence notices of what is really compiled into R5's FFmpeg.

usage: notices.py <FFmpeg source> <build folder>

Reads every source and header that the build used, from the dependency
files (.d) and the objects (.o) in the build folder. It stops with 1 when
one of them is under the GPL: FFmpeg's configure calls the result LGPL,
but it only looks at the switches of a filter, not at the files
(libavfilter/qp_table.c and perlin.c in 8.1.4). Otherwise it prints the
notices of the files, or parts of files, that are not under the LGPL, each
text once with the files it stands in. build-ffmpeg.sh puts them in the
package, because these licences ask for that.
"""

import pathlib
import re
import sys

GRANT = re.compile(r"Permission is hereby granted|Permission to use, copy"
	r"|Permission is granted|Redistribution and use|Independent JPEG Group"
	r"|public domain", re.IGNORECASE)
GPL = re.compile(r"GNU (?:General Public|GPL)|\bGPL ?v?[23]|GPL-[23]")
# Files that name the GPL and are under the LGPL, with the sentence that says
# so. Read the file before adding one (docs/FFMPEG-LICENSE-REPORT.md).
NOT_GPL = {
	"libavcodec/truemotion1data.h":
		"It is redistributed with libavcodec under the GNU LGPL",
}
COMMENT = re.compile(r"/\*.*?\*/|(?:^[ \t]*(?:;|//)[^\n]*\n)+", re.DOTALL | re.MULTILINE)


def used_files(source, build):
	found = set()
	for name in build.rglob("*.d"):
		for word in name.read_text().replace("\\\n", " ").split():
			path = (build / word.rstrip(":")).resolve()
			if path.is_file() and source in path.parents:
				found.add(path)
	for name in build.rglob("*.o"):
		for ending in (".c", ".asm", ".S"):
			path = source / name.relative_to(build).with_suffix(ending)
			if path.is_file():
				found.add(path)
	return sorted(found)


def plain(comment):
	"""The text of a comment, without its frame."""
	lines = []
	for line in comment.splitlines():
		line = re.sub(r"^\s*(?:/\*+|\*+/|\*|;+\*?|//+)\s?", "", line)
		lines.append(re.sub(r"\s*\*+/?\s*$", "", line).rstrip())
	return "\n".join(lines).strip("\n")


def main():
	if len(sys.argv) != 3:
		sys.exit(__doc__.split("\n\n")[1])
	source = pathlib.Path(sys.argv[1]).resolve()
	build = pathlib.Path(sys.argv[2]).resolve()
	files = used_files(source, build)
	if len(files) < 1000:
		sys.exit("only %d source files found: not a finished build" % len(files))

	notices = {}
	gpl = []
	unused = set(NOT_GPL)
	for path in files:
		name = str(path.relative_to(source))
		text = path.read_text(encoding="utf-8", errors="replace")
		for comment in COMMENT.findall(text):
			body = plain(comment)
			words = " ".join(body.split())
			if GPL.search(words):
				if NOT_GPL.get(name, "\0") in words:
					unused.discard(name)
					notices.setdefault(body, []).append(name)
				else:
					gpl.append(name)
			if GRANT.search(words):
				notices.setdefault(body, []).append(name)
	if gpl:
		sys.exit("under the GPL: " + " ".join(sorted(set(gpl))))

	if unused:
		sys.exit("no longer as NOT_GPL says: " + " ".join(sorted(unused)))

	for body, names in sorted(notices.items(), key=lambda item: item[1]):
		print("-" * 72)
		print("\n".join(names) + "\n")
		print(body + "\n")


if __name__ == "__main__":
	main()
