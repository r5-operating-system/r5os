#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Pass jam's output through and mark compiler errors for GitHub.

  jam ... 2>&1 | annotate.py <repo root> <plan.json>

Every line is printed unchanged. A gcc or ld error line also becomes an
"::error file=...,line=...::" workflow command, so it shows on the pull
request's diff. Haiku copies of distro/ files are named by their distro/
path (the map in plan.json, from compile-plan.py). At most MAX errors are
marked; the log has all of them.
"""

import json
import os
import re
import sys

MAX = 20
ERROR = re.compile(
	r"^(?P<file>[^\s:][^:]*):(?P<line>\d+):(?:(?P<col>\d+):)?\s*"
	r"(?:fatal )?error:\s*(?P<msg>.*)$")


def escape(text):
	return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def main(argv):
	root = os.path.abspath(argv[1])
	back = {}
	if len(argv) > 2 and os.path.exists(argv[2]):
		with open(argv[2], encoding="utf-8") as f:
			back = json.load(f).get("back", {})
	marked = 0
	for line in sys.stdin:
		sys.stdout.write(line)
		m = ERROR.match(line.rstrip("\n"))
		if not m or marked >= MAX:
			continue
		path = os.path.normpath(os.path.join(
			os.path.join(root, "haiku", "generated.x86_64"), m.group("file")))
		rel = os.path.relpath(path, root).replace(os.sep, "/")
		if rel.startswith(".."):
			continue
		rel = back.get(rel, rel)
		props = "file=%s,line=%s" % (rel, m.group("line"))
		if m.group("col"):
			props += ",col=%s" % m.group("col")
		sys.stdout.write("::error %s,title=compile error::%s\n"
			% (props, escape(m.group("msg"))))
		marked += 1
	sys.stdout.flush()
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv))
