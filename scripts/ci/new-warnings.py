#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Find compiler warnings on lines that a pull request adds or changes.

  new-warnings.py <repo root> <plan.json> <jam log> <files.json>
  new-warnings.py --test

<files.json> is what GitHub lists for the files of a pull request, one JSON
array for each page ("gh api --paginate .../pulls/N/files"). Each warning is
marked on the pull request with its distro/ path (the map in plan.json, from
compile-plan.py), and the exit status is 1.

Haiku has about 2200 warnings that R5 does not clean up (#5551). So a line that
Haiku's own file has as well does not count: a pull request that needs a Haiku
file first copies it to distro/, and then every line of it is new there.

Not found: a warning that the change causes on a line that it does not touch.
For a file with a very large change GitHub gives no lines. The script says so,
and leaves the file out.
"""

import json
import os
import re
import subprocess
import sys

WARNING = re.compile(
	r"^(?P<file>[^\s:][^:]*):(?P<line>\d+):(?:(?P<col>\d+):)?\s*"
	r"warning:\s*(?P<msg>.*\[-W[^\]]+\])\s*$")
HUNK = re.compile(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@")


def added_lines(patch):
	"""The numbers of the new lines in a patch, with what they say."""
	lines = {}
	number = 0
	for text in patch.split("\n"):
		hunk = HUNK.match(text)
		if hunk:
			number = int(hunk.group(1))
		elif text.startswith("+"):
			lines[number] = text[1:].strip()
			number += 1
		elif not text.startswith(("-", "\\")):
			number += 1
	return lines


def read_pages(text):
	"""One or more JSON arrays behind each other, as one list."""
	decoder = json.JSONDecoder()
	files = []
	text = text.strip()
	while text:
		page, end = decoder.raw_decode(text)
		files += page
		text = text[end:].lstrip()
	return files


def find(log, back, files, haiku_lines):
	"""[(path, line, column, message)], each of them once."""
	changed = {f["filename"]: added_lines(f["patch"])
		for f in files if f.get("patch")}
	found = []
	for text in log:
		match = WARNING.match(text.rstrip("\r\n"))
		if not match:
			continue
		built = os.path.normpath(os.path.join("haiku/generated.x86_64",
			match.group("file"))).replace(os.sep, "/")
		path = back.get(built, built)
		number = int(match.group("line"))
		line = changed.get(path, {}).get(number)
		if line is None or (path != built and line in haiku_lines(built)):
			continue
		warning = (path, number, match.group("col"), match.group("msg"))
		if warning not in found:
			found.append(warning)
	return found


def haiku_reader(root):
	cache = {}

	def read(path):
		if path not in cache:
			# The apply has put the distro/ file over the one on disk.
			result = subprocess.run(["git", "-C", root, "show",
				"HEAD:" + path], capture_output=True, check=False)
			text = result.stdout.decode("utf-8", "replace")
			cache[path] = {line.strip() for line in text.split("\n")}
		return cache[path]
	return read


def escape(text):
	return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def main(argv):
	if len(argv) == 2 and argv[1] == "--test":
		return test()
	if len(argv) != 5:
		sys.stderr.write(__doc__)
		return 2
	with open(argv[2], encoding="utf-8") as plan:
		back = json.load(plan).get("back", {})
	with open(argv[4], encoding="utf-8") as pages:
		files = read_pages(pages.read())
	with open(argv[3], encoding="utf-8", errors="replace") as log:
		found = find(log, back, files, haiku_reader(argv[1]))
	for entry in files:
		if not entry.get("patch") and entry.get("additions"):
			print("No lines from GitHub for %s, not checked"
				% entry["filename"])
	for path, number, column, message in found:
		where = "file=%s,line=%d" % (path, number)
		if column:
			where += ",col=" + column
		print("::error %s,title=new compiler warning::%s"
			% (where, escape(message)))
	print("%d new compiler warning%s" % (len(found),
		"" if len(found) == 1 else "s"))
	return 1 if found else 0


def test():
	patch = ("@@ -1,3 +1,4 @@\n int a;\n-int b;\n+int c;\n+int old;\n int d;\n"
		"@@ -20,2 +21,3 @@ f()\n x\n+\tint unused;\n y\n"
		"\\ No newline at end of file")
	assert added_lines(patch) == {2: "int c;", 3: "int old;",
		22: "int unused;"}
	files = read_pages(json.dumps([{"filename": "distro/a/x.cpp",
		"patch": patch}]) + "\n" + json.dumps([{"filename": "haiku/src/y.cpp",
		"patch": patch}, {"filename": "distro/large.c"}]))
	log = [
		"../src/a/x.cpp:22:6: warning: unused 'x' [-Wunused-variable]\n",
		"../src/a/x.cpp:22:6: warning: unused 'x' [-Wunused-variable]\n",
		"../src/a/x.cpp:3:6: warning: as in Haiku [-Wunused-variable]\n",
		"../src/a/x.cpp:4:6: warning: not changed [-Wunused-variable]\n",
		"../src/y.cpp:3: warning: no column [-Wsign-compare]\n",
		"ld: warning: x.o has a LOAD segment with RWX permissions\n",
	]
	found = find(log, {"haiku/src/a/x.cpp": "distro/a/x.cpp"}, files,
		lambda path: {"int old;"})
	assert found == [
		("distro/a/x.cpp", 22, "6", "unused 'x' [-Wunused-variable]"),
		("haiku/src/y.cpp", 3, None, "no column [-Wsign-compare]")]
	print("new-warnings: ok")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv))
