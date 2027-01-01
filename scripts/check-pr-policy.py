#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Fast policy checks for a pull request (CONTRIBUTING.md, "Checks on a pull request").

Usage:
	python3 scripts/check-pr-policy.py [--apps] [--label NAME]... BASE HEAD
	python3 scripts/check-pr-policy.py --all [REV]

BASE and HEAD are git revisions, for example origin/main and HEAD. The
checks look at what HEAD changes since its merge base with BASE, and read
every file as it is at HEAD. Only git objects are read, never the working
tree, so it works the same in a checkout where haiku/ is a link.

Checks:
	spdx-new-file   a new code file, script or Jamfile carries an
	                SPDX-License-Identifier (in its header, a sidecar
	                <file>.license, or REUSE.toml).
	spdx-snippet    an added or changed line in a file from someone else
	                (Haiku, NTFS-3G, ...) sits between SPDX-SnippetBegin and
	                SPDX-SnippetEnd. A file copied from haiku/ into distro/
	                is compared with that haiku/ file. A line outside the
	                snippets that is byte-identical to its line in the
	                Haiku file (haiku/ at the merge base, then
	                upstream/master when that ref exists) is Haiku's and
	                passes, so a Haiku line can move out of a snippet.
	                With the label upstream-merge the haiku/ file at HEAD
	                counts too, so Haiku's own new lines pass, also a
	                line that the pull request adds to a haiku/ file with
	                the same name.
	haiku-tree      nothing under haiku/ changes. The label upstream-merge
	                allows it.
	line-endings    no file is mostly a CRLF/LF rewrite, and
	                git diff --check finds no whitespace errors.
	                A text in a .catkeys file may end in a space.
	pebble-one-source
	                the R5 pebble has one source (owner, 9 Dec 2026):
	                distro/artwork/r5-symbol.hvif, which programs take from
	                R5Pebble.h. No other file in distro/ holds the pebble:
	                not its HVIF bytes (binary, 0x.. array or rdef hex) and
	                not its drawing coordinates. R5Pebble.h, the About R5
	                program icon and the Settings program icon must hold
	                those bytes exactly. R5Pebble3D.h, the stone of the demo
	                WavePebble 3D, must hold the hashes of
	                r5-pebble-3d.json and of its own body that the
	                generator wrote. The WavePebble 3D program icon must
	                hold the pebble's style and paths byte for byte (the
	                generator places it in perspective), and so must Tracker's
	                icons of the system folder and the boot disk, which show
	                that icon smaller. Every file of distro/ is
	                read, not only the changed ones.
	license-info    Settings > About R5 > License info lists what R5 ships
	                (owner, 10 Dec 2026): every "###" section of
	                THIRD_PARTY_NOTICES.md has an entry in
	                distro/about/licenses.txt or is listed as build-only, and
	                every licence on that page has its text on the image.
	                The rules are scripts/check-license-info.py, run on HEAD.
	gpu-core-neutral
	                the GPU core (r5gpu) is vendor-neutral (Intel GPU plan,
	                step I2a): no file of the core, and no r5gpu header it
	                includes, includes a header whose name is a file of a
	                vendor driver (radeon_hd, intel_extreme); the vendor
	                driver fills r5_gpu_backend_ops instead.
	layer-inside    no program, library or other driver sees the layer under
	                a graphics core that comes from Linux, or that core
	                (docs/design/GPU-LINUX-CORE.md, section 3): only the
	                files of the layer, of the shell and of their tests
	                include a header of the layer that R5 or air/OS named
	                (r5_*.h, lx/*), or the shell's r5_core.h.
	smap            kernel code in distro/ does not read or write user
	                memory directly: not through an area with user access
	                (the #5293 crash), not through an ioctl buffer or a
	                system call's user pointer. The rules and the reviewed
	                exceptions are scripts/check-smap.py and
	                scripts/check-smap-allow.tsv, run on HEAD.
	snippet-placement
	                an SPDX-SnippetBegin or SPDX-SnippetEnd line that the
	                pull request adds or moves in a C or C++ file sits
	                between whole statements, declarations or #if blocks,
	                not inside a statement, an argument list, an
	                initializer list or a brace pair: the code before it
	                does not end in ",", "(", "=", "&&", an operator or a
	                ":" of a ?:; it does not split an if, for, while or
	                else from its body; the code after it does not
	                start with ")", ",", "&&", ".", "->", "?" or ":"; and
	                the code between Begin and End opens and closes the
	                same () and []. When in doubt a marker passes.
	                --all lists every such marker in distro/ without
	                failing, to size the cleanup.
	haiku-style     a line the pull request adds to an R5 or Haiku C/C++
	                file under distro/ passes Haiku's own checker
	                (src/tools/checkstyle, copied unchanged into
	                scripts/haiku-checkstyle). Someone else's code keeps its
	                style: third_party trees, Mesa, libdrm, Skia,
	                wpa_supplicant, NTFS-3G, and files whose header names
	                another owner without Haiku's "MIT License" line.
	indent-tabs     such an added line is indented with tabs, not spaces
	                (" * " in a block comment passes).
	product-name    text a person sees calls this system R5 (owner, 24 Dec
	                2026): an added line under distro/ has no "Haiku" or
	                "BeOS" in a string of a C, C++ or rdef file, and no
	                translation (msgstr of a .po file) says it where the
	                English does not. A copyright, a log line, a comparison
	                and text about Haiku itself pass; the names that stay and
	                the single exceptions are in
	                scripts/check-product-name-allow.tsv.
	ported-from-pair
	                a commit message with Ported-from: also has
	                Ported-from-license:, and the other way round.
	subject-length  a commit subject has at most 72 characters; merge
	                commits are exempt. With the label upstream-merge
	                Haiku's own commits are exempt too: those whose tree
	                has no distro/.
	tested-section  the pull request body (environment variable PR_BODY)
	                has a section headed "How this was tested", as a
	                heading or a bold line. Without PR_BODY it is skipped.

Review rules (docs/REVIEW-RULES.md; the rule number is in each message).
All warn, except review-generated-line. The per-line rules look at the lines
a pull request adds to R5's and Haiku's C and C++ under distro/, like
haiku-style:
	review-assign-in-condition  R12  an assignment in an if condition:
	                                 if ((x = f()) ...) or if (x = f());
	                                 while conditions are left to the reviewer
	review-null-before-delete   R13  if (p), if (p != NULL) or != nullptr
	                                 whose only statement is delete p or
	                                 free(p) (same line, next line or in
	                                 braces), with no else
	review-return-parens        R14  return (value);
	review-dead-code            R10  #if 0, a commented-out print or statement
	review-compare-result       R15  strcmp() and friends used as a boolean
	                                 in an if or while: !strcmp(...), also
	                                 after && or ||, or no comparison after
	                                 the call (on its line or the next)
	review-bautolock            R16  BAutolock instead of AutoLock
	review-return-address       R17  ReturnAddress().Team() or
	                                 IsSourceRemote(), also .Team() on a
	                                 messenger taken from ReturnAddress():
	                                 the reply address is the sender's
	                                 choice, not who sent the message
	review-kernel-stack         R7   a local array of 512 bytes or more in a
	                                 function body of kernel code (a path
	                                 with /kernel/, not a header; not a
	                                 struct, class or union member, not fName)
The others look at the whole pull request:
	review-new-file-license     R2   a new file of R5's own, of any type,
	                                 under a licence other than MIT (not under
	                                 third_party, not a copy of a Haiku file,
	                                 not with third-party-import or
	                                 upstream-merge)
	review-pr-size              R1   more than 1000 changed lines (added plus
	                                 removed) that a reviewer reads
	                                 (third_party, fonts, firmware, catalogs,
	                                 packages, spelling and tracker do not
	                                 count)
	review-pr-title             R3   the title (PR_TITLE) is not
	                                 "Area - what the user gets"
	review-generated-line       R4   FAIL: a "Generated with/by Claude Code"
	                                 attribution line in the body or a commit
	                                 message (not in a quote block, fenced
	                                 code or an HTML comment, not after a
	                                 quote mark; commits
	                                 are skipped under third-party-import
	                                 and upstream-merge)

The labels third-party-import and upstream-merge also skip haiku-style and
indent-tabs: those lines are someone else's.

The label third-party-import turns spdx-new-file and spdx-snippet into
warnings, for a pull request that brings in or updates someone else's code
as a whole (an NTFS-3G update, a new library under distro/third_party).

With --apps the current folder is a checkout of r5-apps, the repository of
the apps that people install from Appsolutely. All its code is R5's, so what
is said above about distro/ holds for the whole repository, and the checks
that read other parts of this repository (pebble-one-source, license-info,
gpu-core-neutral, layer-inside, smap) are left out. Its own exceptions for
product-name are in its scripts/check-product-name-allow.tsv.

Exit status: 0 when nothing failed, 1 when a check failed, 2 on a usage or
git error.
"""
from __future__ import annotations

import argparse
import ast
import fnmatch
import hashlib
import html
import importlib.util
import os
import pathlib
import re
import subprocess
import sys
from dataclasses import dataclass, field

LABEL_UPSTREAM = "upstream-merge"
LABEL_THIRD_PARTY = "third-party-import"

HEADER_LINES = 60

# Files that need a licence header when they are new.
CODE_EXTENSIONS = {
	".c", ".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".h++",
	".m", ".mm", ".s", ".asm", ".inc",
	".py", ".sh", ".bash", ".pl", ".rb", ".js", ".mjs", ".ts", ".java", ".go",
	".rs", ".rdef", ".ps1", ".psm1", ".cmake", ".mk", ".jam", ".recipe", ".awk",
}
CODE_NAMES = {"Jamfile", "Jamrules", "Makefile", "makefile", "GNUmakefile",
	"CMakeLists.txt", "UserBuildConfig"}

C_LIKE = {
	".c", ".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".h++",
	".m", ".mm", ".js", ".mjs", ".ts", ".java", ".go", ".rs", ".rdef", ".inc",
	".css",
}
HASH_COMMENT = {
	".py", ".sh", ".bash", ".pl", ".rb", ".ps1", ".psm1", ".cmake", ".mk",
	".jam", ".recipe", ".awk", ".toml", ".yml", ".yaml", ".cfg", ".conf",
}

# A copyright notice, not the word in a sentence: "Copyright 2006", "(c) 2002",
# "© 2018", "Copyright (c) 2000-2011", "SPDX-FileCopyrightText:".
COPYRIGHT_RE = re.compile(
	r"(copyright\s*(\(c\)|©)?\s*\d{4}|(\(c\)|©)\s*\d{4}|FileCopyrightText:)",
	re.IGNORECASE)
R5_RE = re.compile(r"R5OS|R5 Operating System", re.IGNORECASE)
SNIPPET_BEGIN = "SPDX-SnippetBegin"
SNIPPET_END = "SPDX-SnippetEnd"
LICENSE_ID = "SPDX-License-Identifier:"

# A file that is mostly a CRLF/LF rewrite: at least this many lines differ
# only in their line ending, and they are more than the real changes.
EOL_MIN_LINES = 10

# A new distro/ file counts as a copy of a haiku/ file when it keeps at least
# this share of that file's lines.
SIMILAR = 0.5

# Someone else's code kept as upstream wrote it (docs/LICENSING.md,
# Inventory). New files there need no SPDX header, their whitespace is
# upstream's, and an update is not R5's change.
THIRD_PARTY_DIRS = ("distro/third_party/", "distro/fonts/")

# Where R5's own code is; "" with --apps, for the whole repository.
code_root = "distro/"
# They read files that only this repository has.
R5OS_ONLY_CHECKS = ("pebble-one-source", "license-info", "gpu-core-neutral",
	"layer-inside", "smap")


@dataclass
class Finding:
	level: str  # FAIL, WARN
	check: str
	path: str
	line: int
	message: str


@dataclass
class Report:
	findings: list[Finding] = field(default_factory=list)
	checked: dict[str, int] = field(default_factory=dict)
	skipped_third_party: int = 0
	notes: list[str] = field(default_factory=list)

	def add(self, level, check, path, line, message):
		self.findings.append(Finding(level, check, path, line, message))

	def count(self, check):
		self.checked[check] = self.checked.get(check, 0) + 1


class GitError(Exception):
	pass


def git(*args: str, check: bool = True) -> bytes:
	result = subprocess.run(["git", *args], stdout=subprocess.PIPE,
		stderr=subprocess.PIPE)
	if check and result.returncode != 0:
		raise GitError(f"git {' '.join(args)}: "
			+ result.stderr.decode("utf-8", "replace").strip())
	return result.stdout


class Blobs:
	"""Reads files from git objects through one git cat-file --batch."""

	def __init__(self):
		self.process = subprocess.Popen(["git", "cat-file", "--batch"],
			stdin=subprocess.PIPE, stdout=subprocess.PIPE)
		self.cache = {}

	def get(self, rev: str, path: str) -> bytes | None:
		key = f"{rev}:{path}"
		if key in self.cache:
			return self.cache[key]
		self.process.stdin.write(key.encode("utf-8", "surrogateescape") + b"\n")
		self.process.stdin.flush()
		header = self.process.stdout.readline().split()
		data = None
		if len(header) == 3 and header[1] == b"blob":
			data = self.process.stdout.read(int(header[2]))
			self.process.stdout.read(1)
		elif len(header) == 3:
			self.process.stdout.read(int(header[2]) + 1)
		self.cache[key] = data
		return data

	def exists(self, rev: str, path: str) -> bool:
		return self.get(rev, path) is not None

	def close(self):
		self.process.stdin.close()
		self.process.wait()


def decode(data: bytes) -> str:
	return data.decode("utf-8", "replace")


def split_lines(text: str) -> list[str]:
	"""Lines without their line ending (LF, CRLF or a lone CR at the end)."""
	return [line.rstrip("\r") for line in text.split("\n")]


def is_binary(data: bytes) -> bool:
	return b"\0" in data[:8000]


@dataclass
class Change:
	status: str  # A, M, D, R, C, T
	path: str  # path at HEAD (old path for D)
	old_path: str | None  # path at the merge base (A: None)


def changed_files(base: str, head: str) -> list[Change]:
	out = git("diff", "--name-status", "-z", "-M", "--no-color", base, head)
	parts = out.decode("utf-8", "surrogateescape").split("\0")
	changes = []
	i = 0
	while i < len(parts) and parts[i]:
		status = parts[i][0]
		if status in "RC":
			changes.append(Change(status, parts[i + 2], parts[i + 1]))
			i += 3
		else:
			path = parts[i + 1]
			changes.append(Change(status, path, None if status == "A" else path))
			i += 2
	return changes


def numstat(base: str, head: str, ignore_cr: bool) -> dict[str, int]:
	"""Added lines per path at HEAD; binary files are left out."""
	args = ["diff", "--numstat", "-z", "-M", "--no-color"]
	if ignore_cr:
		args.append("--ignore-cr-at-eol")
	parts = git(*args, base, head).decode("utf-8", "surrogateescape").split("\0")
	added = {}
	i = 0
	while i < len(parts) and parts[i]:
		fields = parts[i].split("\t")
		if fields[2] == "":
			path = parts[i + 2]
			i += 3
		else:
			path = fields[2]
			i += 1
		if fields[0] != "-":
			added[path] = int(fields[0])
	return added


def diff_check_all(base: str, head: str) -> dict[str, list[tuple[int, str]]]:
	"""git diff --check for the whole pull request, per path."""
	out = git("-c", "core.whitespace=cr-at-eol", "diff", "--check", "-M",
		"--no-color", base, head, check=False)
	return parse_diff_check(out)


def diff_check_pair(origin_spec: str, head_spec: str) -> list[tuple[int, str]]:
	out = git("-c", "core.whitespace=cr-at-eol", "diff", "--check",
		"--no-color", "--no-renames", origin_spec, head_spec, check=False)
	results = []
	for found in parse_diff_check(out).values():
		results.extend(found)
	return results


def parse_diff_check(out: bytes) -> dict[str, list[tuple[int, str]]]:
	results: dict[str, list[tuple[int, str]]] = {}
	for line in out.decode("utf-8", "surrogateescape").splitlines():
		if line.startswith("+"):
			continue
		match = re.match(r"^(.*?):(\d+): (.*)$", line)
		if match:
			results.setdefault(match.group(1), []).append(
				(int(match.group(2)), "git diff --check: " + match.group(3)))
	return results


def added_lines(origin_spec: str, head_spec: str,
		keep_moved: bool = False) -> list[int]:
	"""Line numbers at HEAD that are new or changed against the origin.

	A line that only gains or loses spaces or a comma or semicolon at its
	end against a removed line of the same hunk is left out: adding an
	item to a list changes the line before it, and that is not new work.
	With keep_moved such a line counts too (a marker moved in a hunk).
	"""
	out = decode(git("diff", "-U0", "--no-color", "--no-renames",
		"--ignore-cr-at-eol", origin_spec, head_spec))
	added = []
	hunk_added: list[tuple[int, str]] = []
	hunk_removed: set[str] = set()

	def flush():
		for number, text in hunk_added:
			if keep_moved or trivial(text) not in hunk_removed:
				added.append(number)
		hunk_added.clear()
		hunk_removed.clear()

	new_line = 0
	in_hunk = False
	for line in out.split("\n"):
		if line.startswith("@@"):
			flush()
			match = re.match(r"@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@", line)
			new_line = int(match.group(1))
			in_hunk = True
			continue
		if not in_hunk:
			continue
		if line.startswith("+"):
			hunk_added.append((new_line, line[1:]))
			new_line += 1
		elif line.startswith("-"):
			hunk_removed.add(trivial(line[1:]))
		elif line.startswith(" "):
			new_line += 1
	flush()
	return added


def trivial(text: str) -> str:
	"""A line without its spaces and without a trailing comma or semicolon."""
	return re.sub(r"\s+", "", text).rstrip(",;")


def extension(path: str) -> str:
	name = os.path.basename(path)
	if name.endswith(".in"):
		name = name[:-3]
	return os.path.splitext(name)[1].lower()


def needs_header(path: str, data: bytes) -> bool:
	name = os.path.basename(path)
	if name in CODE_NAMES or name.startswith("Jamfile"):
		return True
	if extension(path) in CODE_EXTENSIONS:
		return True
	# An executable script without an extension.
	return "." not in name and data.startswith(b"#!")


def code_line_flags(lines: list[str], path: str) -> list[bool]:
	"""For each line: does it hold something other than comments and space?"""
	ext = extension(path)
	name = os.path.basename(path)
	if ext in C_LIKE:
		return c_code_lines(lines)
	if ext in HASH_COMMENT or name in CODE_NAMES or name.startswith("Jamfile") \
			or (lines and lines[0].startswith("#!")):
		return [bool(line.strip()) and not line.strip().startswith("#")
			for line in lines]
	return [bool(line.strip()) for line in lines]


def c_code_lines(lines: list[str]) -> list[bool]:
	flags = []
	in_block = False
	for line in lines:
		code = False
		i = 0
		n = len(line)
		while i < n:
			ch = line[i]
			if in_block:
				end = line.find("*/", i)
				if end < 0:
					i = n
				else:
					in_block = False
					i = end + 2
				continue
			if ch in " \t\f\v":
				i += 1
				continue
			if line.startswith("//", i):
				break
			if line.startswith("/*", i):
				in_block = True
				i += 2
				continue
			code = True
			if ch in "\"'":
				quote = ch
				i += 1
				while i < n and line[i] != quote:
					i += 2 if line[i] == "\\" else 1
				i += 1
				continue
			i += 1
		flags.append(code)
	return flags


def snippet_cover(lines: list[str]) -> tuple[list[bool], list[tuple[int, str]]]:
	"""Which lines sit inside a snippet block, and any unbalanced markers."""
	covered = [False] * len(lines)
	problems = []
	open_line = 0
	for number, line in enumerate(lines, 1):
		if SNIPPET_BEGIN in line:
			if open_line:
				problems.append((number, f"{SNIPPET_BEGIN} inside the block "
					f"that starts on line {open_line}"))
			open_line = open_line or number
		if open_line:
			covered[number - 1] = True
		if SNIPPET_END in line:
			if not open_line:
				problems.append((number, f"{SNIPPET_END} without a "
					f"{SNIPPET_BEGIN} before it"))
			open_line = 0
	if open_line:
		problems.append((open_line, f"{SNIPPET_BEGIN} without a {SNIPPET_END}"))
	return covered, problems


def header_region(lines: list[str]) -> list[str]:
	covered, _ = snippet_cover(lines)
	return [line for line, inside in zip(lines[:HEADER_LINES], covered)
		if not inside]


def has_license_id(lines: list[str]) -> bool:
	return any(LICENSE_ID in line for line in header_region(lines))


def r5_own(lines: list[str]) -> bool:
	"""An R5 file: an SPDX licence line and no one else's copyright notice."""
	return has_license_id(lines) and foreign_owner(lines) is None


def foreign_owner(lines: list[str]) -> str | None:
	"""The first copyright line in the header that is not R5's, if any."""
	header = header_region(lines)
	file_license = ""
	for line in header:
		if LICENSE_ID in line:
			file_license = line.split(LICENSE_ID, 1)[1].strip(" */#-")
	for line in header:
		if "SPDX-SnippetCopyrightText" in line:
			continue
		if not COPYRIGHT_RE.search(line) or R5_RE.search(line):
			continue
		if "SPDX-FileCopyrightText" in line and file_license.startswith("MIT"):
			# A REUSE header with someone's own name on an MIT file: an R5
			# file written by an outside contributor (CONTRIBUTING.md).
			continue
		return line.strip(" \t*/#")
	return None


class HaikuTree:
	"""The haiku/ files at the merge base, to find where a distro/ copy came from."""

	def __init__(self, blobs: Blobs, merge_base: str):
		self.blobs = blobs
		self.merge_base = merge_base
		self.by_name: dict[str, list[str]] = {}
		self.object_id: dict[str, str] = {}
		out = git("ls-tree", "-r", "-z", merge_base, "haiku/")
		for entry in out.decode("utf-8", "surrogateescape").split("\0"):
			if not entry:
				continue
			info, path = entry.split("\t", 1)
			self.object_id[path] = info.split()[2]
			self.by_name.setdefault(path.rsplit("/", 1)[-1], []).append(path)

	def candidate(self, path: str) -> str | None:
		"""The haiku/ file that distro/<part>/<path> would be a copy of.

		First the same path under haiku/, then the haiku/ file with the
		same name and the longest matching tail of the path (at least the
		directory and the name).
		"""
		parts = path.split("/")
		if len(parts) < 3 or parts[0] != "distro":
			return None
		candidates = self.by_name.get(parts[-1], [])
		if not candidates:
			return None
		direct = "haiku/" + "/".join(parts[2:])

		def tail(candidate):
			other = candidate.split("/")
			n = 0
			while n < min(len(other), len(parts)) and other[-1 - n] == parts[-1 - n]:
				n += 1
			return n

		best = min(candidates, key=lambda c: (c != direct, -tail(c), c))
		if best != direct and tail(best) < 2:
			return None
		return best

	def origin(self, path: str, data: bytes) -> str | None:
		"""The candidate, when it shares most of its lines with the new file."""
		best = self.candidate(path)
		if best is None:
			return None
		original = self.blobs.get(self.merge_base, best)
		if original is None or similarity(original, data) < SIMILAR:
			return None
		return best


def unchanged_lines(origin_spec: str, head_spec: str, total: int) -> set[int]:
	"""Line numbers at HEAD that git diff keeps as context against the origin.

	No fuzzy match: a line counts only when it is byte-identical to its
	line in the origin (a CR at the end aside, which line-endings checks).
	"""
	out = decode(git("diff", "-U0", "--no-color", "--no-renames",
		"--ignore-cr-at-eol", origin_spec, head_spec))
	added: set[int] = set()
	new_line = 0
	in_hunk = False
	for line in out.split("\n"):
		if line.startswith("@@"):
			match = re.match(r"@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@", line)
			new_line = int(match.group(1))
			in_hunk = True
			continue
		if not in_hunk:
			continue
		if line.startswith("+"):
			added.add(new_line)
			new_line += 1
	return set(range(1, total + 1)) - added


def lines_from_haiku(haiku: "HaikuTree", path: str, data: bytes,
		head: str) -> set[int]:
	"""Line numbers of the lines this pull request also adds to haiku/.

	Only haiku/ files with the same name count. A line that says nothing, such
	as a lone brace, does not.
	"""
	brought: set[str] = set()
	for name in haiku.by_name.get(path.rsplit("/", 1)[-1], []):
		new = haiku.blobs.get(head, name)
		old = haiku.blobs.get(haiku.merge_base, name)
		if new is None or old is None or new == old:
			continue
		brought |= {line.rstrip("\r") for line in split_lines(decode(new))} \
			- {line.rstrip("\r") for line in split_lines(decode(old))}
	return {number for number, line in enumerate(split_lines(decode(data)), 1)
		if line.rstrip("\r") in brought and re.search(r"\w", line)}


def haiku_identical(haiku: "HaikuTree", path: str, data: bytes,
		head_spec: str, total: int, head: str = "",
		upstream_merge: bool = False) -> set[int]:
	"""Line numbers at HEAD that are Haiku's, unchanged.

	The origin is the haiku/ file at the merge base that the check finds
	for a new copy, then the same file on upstream/master when that ref
	exists.

	With the label upstream-merge (owner, 10 Dec 2026) the haiku/ file at
	HEAD counts too, since that pull request brings the new Haiku into
	haiku/ itself. The copy may then match the new Haiku file rather than
	the old one, and when the path does not point at one haiku/ file, the
	only haiku/ file with the same name is taken; either way the copy must
	share most of its lines with it. A line still passes only when git diff keeps it
	byte-identical.

	With the label a line also passes when the pull request adds that same
	line to a haiku/ file with the same name (owner, 28 Dec 2026). The copy
	can be too different from Haiku's file for the comparison above, or can
	have been compared with another file of that name.
	"""
	brought = set()
	if upstream_merge and head:
		brought = lines_from_haiku(haiku, path, data, head)
	origin = haiku.origin(path, data)
	if origin is None and upstream_merge:
		names = haiku.by_name.get(path.rsplit("/", 1)[-1], [])
		tries = [haiku.candidate(path)] + (names if len(names) == 1 else [])
		for name in tries:
			if name is None:
				continue
			original = haiku.blobs.get(head, name) if head else None
			if original is None:
				original = haiku.blobs.get(haiku.merge_base, name)
			if original is not None and similarity(original, data) >= SIMILAR:
				origin = name
				break
	if origin is None:
		return brought
	same = brought | unchanged_lines(f"{haiku.merge_base}:{origin}",
		head_spec, total)
	upstream = f"upstream/master:{origin[len('haiku/'):]}"
	if subprocess.run(["git", "cat-file", "-e", upstream],
			stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0:
		same |= unchanged_lines(upstream, head_spec, total)
	if upstream_merge and head and subprocess.run(
			["git", "cat-file", "-e", f"{head}:{origin}"],
			stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0:
		same |= unchanged_lines(f"{head}:{origin}", head_spec, total)
	return same


def prefetch(object_ids: list[str]) -> None:
	"""Fetch missing objects of a partial clone in one request."""
	if not object_ids:
		return
	remote = decode(git("config", "--get", "extensions.partialClone",
		check=False)).strip()
	if not remote:
		promisors = decode(git("config", "--get-regexp",
			r"^remote\..*\.promisor$", check=False)).split("\n")
		remote = next((line.split()[0][len("remote."):-len(".promisor")]
			for line in promisors if line.endswith(" true")), "")
	if not remote:
		return
	subprocess.run(["git", "-c", "fetch.negotiationAlgorithm=noop", "fetch",
		remote, "--no-tags", "--no-write-fetch-head", "--recurse-submodules=no",
		"--filter=blob:none", "--stdin"],
		input="".join(oid + "\n" for oid in object_ids).encode(),
		stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def similarity(original: bytes, new: bytes) -> float:
	"""The share of the original's non-blank lines that are still in the copy."""
	old_lines = {line.strip() for line in decode(original).splitlines()
		if line.strip()}
	if not old_lines:
		return 0.0
	new_lines = {line.strip() for line in decode(new).splitlines()}
	return len(old_lines & new_lines) / len(old_lines)


def reuse_globs(blobs: Blobs, head: str) -> list[str]:
	data = blobs.get(head, "REUSE.toml")
	if data is None:
		return []
	try:
		import tomllib
		parsed = tomllib.loads(decode(data))
	except Exception:
		return []
	globs = []
	for annotation in parsed.get("annotations", []):
		if "SPDX-License-Identifier" not in annotation:
			continue
		paths = annotation.get("path", [])
		globs.extend([paths] if isinstance(paths, str) else paths)
	return globs


def reuse_covers(globs: list[str], path: str) -> bool:
	for pattern in globs:
		if fnmatch.fnmatchcase(path, pattern.replace("**/", "*").replace("**", "*")):
			return True
	return False


# The R5 pebble (docs/ICONS.md, "The pebble"). One source: the artwork's
# HVIF. The files that may hold its bytes, each checked for an exact copy.
PEBBLE_SOURCE = "distro/artwork/r5-symbol.hvif"
PEBBLE_HEADER = "distro/desktop/headers/private/interface/R5Pebble.h"
PEBBLE_ABOUT_RDEF = "distro/rest/src/apps/aboutsystem/AboutSystem.rdef"
# The program icon of WavePebble 3D: the pebble in perspective, written
# by the generator. Its icon holds the pebble's style and paths byte for byte.
PEBBLE_WAVE_RDEF = "distro/apps/pebble3d/WavePebble3D.rdef"
# Icons that show the pebble of that icon, smaller (owner, 23 Dec 2026): the
# system folder and the boot disk. They hold the same style and paths.
PEBBLE_PLACED = {
	PEBBLE_WAVE_RDEF: "generate-r5-artwork.py --install",
	"distro/desktop/src/kits/tracker/TrackerIcons.rdef":
		"generate-tracker-folder-icons.py",
	"distro/desktop/src/kits/tracker/r5_nvme_boot_icon.h":
		"generate-tracker-folder-icons.py",
}
# The stone of the demo WavePebble 3D (docs/design/PEBBLE-3D.md): written by
# the generator from the same mesh as the JSON. Its comment holds the sha256
# of that JSON and of its own body, so a header edited by hand fails.
PEBBLE_3D_HEADER = "distro/desktop/headers/private/interface/R5Pebble3D.h"
PEBBLE_3D_JSON = "distro/artwork/r5-pebble-3d.json"
PEBBLE_3D_BODY_START = b"#ifndef _R5_PEBBLE_3D_H\n"
# The artwork itself: the master SVG, the HVIF, the brand kit, the splash.
PEBBLE_ARTWORK_DIR = "distro/artwork/"
PEBBLE_EXTENSIONS = {
	".hvif", ".icon", ".rdef", ".inc", ".h", ".hh", ".hpp", ".c", ".cc",
	".cpp", ".cxx", ".m", ".mm", ".py", ".svg", ".js", ".html",
}
# The drop of r5-full (r5-symbol.svg: M54,24 C42,24 37,32 43,42) in any
# notation: an SVG path, BShape points, a list of numbers. Up to two other
# numbers may stand between two of these (an array index, a count).
PEBBLE_DRAWN = (54, 24, 42, 24, 37, 32, 43, 42)
NUMBER_RE = re.compile(r"(?<![\w.])\d+(?:\.\d+)?")


def drawn_pebble_line(text: str) -> int:
	"""The line where the pebble's drop is written out, or 0."""
	numbers = [(float(m.group()), m.start()) for m in NUMBER_RE.finditer(text)]
	for first, (value, offset) in enumerate(numbers):
		if value != PEBBLE_DRAWN[0]:
			continue
		at = first
		found = True
		for wanted in PEBBLE_DRAWN[1:]:
			for step in range(1, 4):
				if at + step < len(numbers) and numbers[at + step][0] == wanted:
					at += step
					break
			else:
				found = False
				break
		if found:
			return text.count("\n", 0, offset) + 1
	return 0
HEX_ARRAY_RE = re.compile(r"0x([0-9a-fA-F]{2})")
RDEF_HEX_RE = re.compile(r'\$"([0-9a-fA-F]*)"')


def hvif_path_section(data: bytes) -> bytes:
	"""The path section of an HVIF whose styles are solid colours or
	gradients: the bytes from the path count up to the shape count."""
	at = 4
	styles = data[at]
	at += 1
	for _ in range(styles):
		kind = data[at]
		at += 1
		if kind == 1:
			at += 4
		elif kind == 3:
			at += 3
		elif kind == 4:
			at += 2
		elif kind == 5:
			at += 1
		elif kind == 2:
			flags = data[at + 1]
			stops = data[at + 2]
			at += 3
			if flags & 2:
				at += 6 * 3
			for _ in range(stops):
				at += 1
				if flags & 16:
					at += 1 if flags & 4 else 2
				else:
					at += 3 if flags & 4 else 4
		else:
			raise ValueError(f"style type {kind}")
	start = at
	paths = data[at]
	at += 1
	for _ in range(paths):
		flags = data[at]
		points = data[at + 1]
		at += 2

		def coord(position):
			return position + (2 if data[position] & 128 else 1)

		if flags & 4:
			commands = []
			for index in range((points + 3) // 4):
				byte = data[at + index]
				commands += [(byte >> (2 * k)) & 3 for k in range(4)]
			at += (points + 3) // 4
			for command in commands[:points]:
				count = {0: 1, 1: 1, 2: 2, 3: 6}[command]
				for _ in range(count):
					at = coord(at)
		else:
			count = 2 if flags & 8 else 6
			for _ in range(points * count):
				at = coord(at)
	return data[start:at]


def pebble_hex_forms(data: bytes, path: str) -> list[str]:
	"""Every way a file can hold HVIF bytes, as lower-case hex strings."""
	forms = [data.hex()]
	text = data.decode("utf-8", "replace")
	if extension(path) != ".hvif":
		forms.append("".join(HEX_ARRAY_RE.findall(text)).lower())
		forms.append("".join(RDEF_HEX_RE.findall(text)).lower())
	return forms


def pebble_3d_problem(blobs: Blobs, head: str, data: bytes) -> str:
	"""Why R5Pebble3D.h is not what the generator wrote, or ''."""
	data = data.replace(b"\r\n", b"\n")
	start = data.find(PEBBLE_3D_BODY_START)
	json_hash = re.search(rb"json sha256 ([0-9a-f]{64})", data[:max(start, 0)])
	body_hash = re.search(rb"body sha256 ([0-9a-f]{64})", data[:max(start, 0)])
	if start < 0 or json_hash is None or body_hash is None:
		return "has no generator hashes"
	if hashlib.sha256(data[start:]).hexdigest() != body_hash.group(1).decode():
		return "was changed by hand"
	stone = blobs.get(head, PEBBLE_3D_JSON)
	if stone is None:
		return f"has no {PEBBLE_3D_JSON} to come from"
	stone = stone.replace(b"\r\n", b"\n")
	if hashlib.sha256(stone).hexdigest() != json_hash.group(1).decode():
		return f"does not match {PEBBLE_3D_JSON}"
	return ""


def check_pebble(report: Report, blobs: Blobs, head: str) -> None:
	name = "pebble-one-source"
	source = blobs.get(head, PEBBLE_SOURCE)
	if source is None:
		report.add("FAIL", name, PEBBLE_SOURCE, 0, "the pebble source is missing")
		return
	paths_hex = hvif_path_section(source)[1:].hex()
	# The pebble's own styles: between the style count and the path section.
	style_hex = source[5:source.find(hvif_path_section(source))].hex()
	# Two fingerprints: the first 24 bytes of the circle, the first 24 of
	# the drop. A copy of the pebble holds at least one of them.
	marks = [paths_hex[:48], paths_hex[len(paths_hex) // 2:][:48]]
	source_hex = source.hex()
	exact = {
		PEBBLE_HEADER: "R5Pebble.h is written by scripts/generate-r5-artwork.py "
			"--install",
		PEBBLE_ABOUT_RDEF: "its vector_icon is written by "
			"scripts/generate-r5-artwork.py --install",
	}
	files = []
	object_ids = []
	for line in decode(git("ls-tree", "-r", head, "--", "distro")).splitlines():
		meta, _, path = line.partition("	")
		if path.startswith(PEBBLE_ARTWORK_DIR) or path.startswith(THIRD_PARTY_DIRS):
			continue
		if extension(path) not in PEBBLE_EXTENSIONS:
			continue
		files.append(path)
		object_ids.append(meta.split()[2])
	# In a partial clone (CI), fetch all of them in one request; read one by
	# one, each file would be a fetch of its own.
	prefetch(object_ids)
	for path in files:
		data = blobs.get(head, path)
		if data is None:
			continue
		report.count(name)
		if path == PEBBLE_3D_HEADER:
			problem = pebble_3d_problem(blobs, head, data)
			if problem:
				report.add("FAIL", name, path, 0, problem + "; it is written by "
					"scripts/generate-r5-artwork.py --install")
			continue
		forms = pebble_hex_forms(data, path)
		if path in exact:
			if not any(source_hex == form or (path == PEBBLE_ABOUT_RDEF
					and source_hex in form) for form in forms):
				report.add("FAIL", name, path, 0, "does not hold the pebble of "
					f"{PEBBLE_SOURCE} byte for byte; {exact[path]}")
			continue
		if path in PEBBLE_PLACED:
			if not any(style_hex in form and paths_hex in form for form in forms):
				report.add("FAIL", name, path, 0, "its icon does not hold the "
					f"pebble of {PEBBLE_SOURCE} byte for byte; it is written "
					f"by scripts/{PEBBLE_PLACED[path]}")
			continue
		if any(mark in form for form in forms for mark in marks):
			report.add("FAIL", name, path, 0, "holds a copy of the pebble; "
				"include <R5Pebble.h> and draw it with r5_pebble_bitmap()")
			continue
		if extension(path) != ".hvif":
			line = drawn_pebble_line(data.decode("utf-8", "replace"))
			if line:
				report.add("FAIL", name, path, line, "draws the pebble from its "
					"own coordinates; draw it with r5_pebble_bitmap() "
					"(R5Pebble.h)")
	for path in exact:
		if path not in files:
			report.add("FAIL", name, path, 0, f"is missing; {exact[path]}")


GPU_CORE_DIR = "distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/"
GPU_CORE_HEADERS = "distro/graphics/headers/private/r5gpu/"
GPU_VENDORS = ("radeon_hd", "intel_extreme")
GPU_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)


def check_gpu_core(report: Report, blobs: Blobs, head: str) -> None:
	name = "gpu-core-neutral"
	vendor_names: dict[str, str] = {}
	core: list[str] = []
	shared: set[str] = set()
	for line in decode(git("ls-tree", "-r", "--name-only", head, "--",
			"distro", "haiku/headers", "haiku/src/add-ons")).splitlines():
		parts = line.split("/")
		if line.startswith(GPU_CORE_DIR):
			core.append(line)
		elif line.startswith(GPU_CORE_HEADERS):
			shared.add(line[len(GPU_CORE_HEADERS):])
		elif line.endswith(".h") and any(v in parts[:-1] for v in GPU_VENDORS):
			vendor_names.setdefault(parts[-1], line)
	todo = [p for p in core if extension(p) in (".cpp", ".h")]
	seen = set(todo)
	while todo:
		path = todo.pop()
		data = blobs.get(head, path)
		if data is None:
			continue
		report.count(name)
		text = decode(data)
		for match in GPU_INCLUDE.finditer(text):
			included = match.group(1)
			base = included.rsplit("/", 1)[-1]
			line = text.count("\n", 0, match.start()) + 1
			if base in vendor_names:
				report.add("FAIL", name, path, line, f"includes {included}, "
					f"which is the vendor driver file {vendor_names[base]}; "
					"put the vendor part behind r5_gpu_backend_ops")
			elif included in shared:
				header = GPU_CORE_HEADERS + included
				if header not in seen:
					seen.add(header)
					todo.append(header)


GPU_LAYERS = ("distro/graphics/linux-layer/",
	"distro/third_party/linux-layer/")
# the shell, and the driver that puts the layer, a core and the shell together
GPU_SHELL = ("distro/graphics/gpu-shell/", "distro/graphics/gpu-driver/")
GPU_LAYER_HEADER = re.compile(r"^include/((?:lx/|r5_)[^/]*\.h)$")


def check_layer_inside(report: Report, blobs: Blobs, head: str) -> None:
	name = "layer-inside"
	files = decode(git("ls-tree", "-r", "--name-only", head, "--",
		"distro")).splitlines()
	hidden = {"r5_core.h"}
	for path in files:
		for layer in GPU_LAYERS:
			if path.startswith(layer):
				match = GPU_LAYER_HEADER.match(path[len(layer):])
				if match:
					hidden.add(match.group(1))
	# git grep reads all of distro/ in a second; the files one by one do not
	found = decode(git("grep", "-nE", r'^[[:space:]]*#[[:space:]]*include',
		head, "--", "distro", check=False)).splitlines()
	for entry in found:
		path, line, text = entry[len(head) + 1:].split(":", 2)
		if path.startswith(GPU_LAYERS + GPU_SHELL):
			continue
		match = GPU_INCLUDE.match(text)
		if match and match.group(1) in hidden:
			report.add("FAIL", name, path, int(line), "includes "
				f"{match.group(1)}, which is inside the layer or the shell of "
				"a graphics driver; use r5_gpu.h")
	report.count(name)


def check_license_info(report: Report, blobs: Blobs, head: str) -> None:
	name = "license-info"
	spec = importlib.util.spec_from_file_location("check_license_info",
		pathlib.Path(__file__).resolve().parent / "check-license-info.py")
	module = importlib.util.module_from_spec(spec)
	spec.loader.exec_module(module)

	def read(path: str) -> str | None:
		data = blobs.get(head, path)
		return None if data is None else decode(data)

	report.count(name)
	try:
		errors, _ = module.find_problems(read)
	except SystemExit as error:
		errors = [str(error)]
	for error in errors:
		report.add("FAIL", name, "distro/about/licenses.txt", 0, error)


def check_smap(report: Report, blobs: Blobs, head: str) -> None:
	name = "smap"
	spec = importlib.util.spec_from_file_location("check_smap",
		pathlib.Path(__file__).resolve().parent / "check-smap.py")
	module = importlib.util.module_from_spec(spec)
	# its dataclasses look the module up in sys.modules while it loads
	sys.modules[spec.name] = module
	spec.loader.exec_module(module)

	def read(path: str) -> str | None:
		data = blobs.get(head, path)
		return None if data is None else decode(data)

	paths = decode(git("ls-tree", "-r", "--name-only", head, "--",
		"distro")).splitlines()
	findings, errors, count = module.find_problems(read, paths)
	report.checked[name] = count
	for finding in findings:
		report.add("FAIL", name, finding.path, finding.line,
			f"{finding.kind}: {finding.message}")
	for error in errors:
		report.add("FAIL", name, module.ALLOW, 0, error)


# SPDX snippet markers sit between whole statements (AGENTS.md, Licensing).
# Only C, C++ and Objective-C sources and headers are read.
PLACEMENT_EXTENSIONS = {
	".c", ".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".h++",
	".m", ".mm",
}
PLACEMENT_MESSAGE = ("an SPDX snippet must wrap whole statements, not part of "
	"one (AGENTS.md, Licensing)")
# The code line before a marker ends in the middle of an expression. A lone
# "*", "&" or ">" is left out: it may end a type (BView*, template<...>).
OPEN_END_RE = re.compile(
	r"(,|\(|\[|=|&&|\|\||->|::|\?|(?<!\+)\+|(?<!-)-|/|%|\||\^|<<|>>|!|~)$")
# The code line after a marker starts in the middle of an expression.
OPEN_START_RE = re.compile(r"^(\)|\]|,|&&|\|\||\.(?!\.\.)|->|\?|:(?!:))")
CONTROL_RE = re.compile(r"^(}\s*)?(if|else\s+if|for|while|switch)\b.*\)$")


def c_code_text(lines: list[str]) -> list[str | None]:
	"""For each line: its code without comments and string contents, or None.

	A preprocessor line (and the lines a backslash continues it onto) gives
	"#".
	"""
	result: list[str | None] = []
	in_block = False
	in_macro = False
	for line in lines:
		if in_macro:
			in_macro = line.rstrip().endswith("\\")
			result.append("#")
			continue
		parts = []
		i = 0
		n = len(line)
		while i < n:
			if in_block:
				end = line.find("*/", i)
				if end < 0:
					i = n
				else:
					in_block = False
					i = end + 2
					parts.append(" ")
				continue
			if line.startswith("//", i):
				break
			if line.startswith("/*", i):
				in_block = True
				i += 2
				continue
			ch = line[i]
			if ch in "\"'":
				quote = ch
				i += 1
				while i < n and line[i] != quote:
					i += 2 if line[i] == "\\" else 1
				i += 1
				parts.append(quote + quote)
				continue
			parts.append(ch)
			i += 1
		code = "".join(parts).strip()
		if code.startswith("#"):
			in_macro = line.rstrip().endswith("\\")
			result.append("#")
		else:
			result.append(code or None)
	return result


def bracket_balance(code: list[str | None]) -> dict[str, int] | None:
	"""Opened minus closed () and [] in these code lines.

	None when a preprocessor line sits among them: #if branches may each
	open one, so a count says nothing. Braces and #if blocks are checked
	by snippet_block_problem().
	"""
	counts = {"(": 0, "[": 0}
	closing = {")": "(", "]": "["}
	for text in code:
		if text is None:
			continue
		if text == "#":
			return None
		for ch in text:
			if ch in counts:
				counts[ch] += 1
			elif ch in closing:
				counts[closing[ch]] -= 1
	return counts


PP_DIRECTIVE_RE = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b")


def snippet_block_problem(lines: list[str], code: list[str | None],
		first: int, last: int) -> str | None:
	"""Why the code on lines first..last (1-based) is not whole blocks.

	Braces and #if/#endif must balance, an #else or #elif must not split
	the snippet from its #if, and the snippet must not start with a "}".
	"""
	depth = 0
	split_branches = False
	braces = 0
	lowest = 0
	first_code = None
	for index in range(first - 1, last):
		text = code[index]
		if text is None:
			continue
		if first_code is None:
			first_code = text
		if text == "#":
			match = PP_DIRECTIVE_RE.match(lines[index])
			if not match:
				continue
			word = match.group(1)
			if word.startswith("if"):
				depth += 1
			elif word == "endif":
				depth -= 1
				if depth < 0:
					return "it closes an #if opened before it"
			elif depth == 0:
				return f"its #{word} belongs to an #if before it"
			else:
				split_branches = True
			continue
		for ch in text:
			if ch == "{":
				braces += 1
			elif ch == "}":
				braces -= 1
				lowest = min(lowest, braces)
	if depth > 0:
		return "it opens an #if that ends after it"
	if first_code is not None and first_code.startswith("}"):
		return "it starts with a '}' that closes code before it"
	if split_branches:
		# Each #if branch may open its own brace: a count says nothing.
		return None
	if lowest < 0:
		return f"it closes {-lowest} '}}' opened before it"
	if braces > 0:
		return f"it leaves {braces} '{{' open after it"
	return None


def snippet_placement(lines: list[str]) -> list[tuple[int, str]]:
	"""Markers that sit inside a statement, an argument list or a brace pair.

	Returns (line, why) for each such marker. When in doubt a marker passes.
	"""
	code = c_code_text(lines)
	markers = [number for number, line in enumerate(lines, 1)
		if SNIPPET_BEGIN in line or SNIPPET_END in line]
	problems: dict[int, str] = {}

	def code_before(number):
		for index in range(number - 2, -1, -1):
			if code[index] is not None:
				return code[index], lines[index].strip()
		return None, None

	def code_after(number):
		for index in range(number, len(code)):
			if code[index] is not None:
				return code[index], lines[index].strip()
		return None, None

	for number in markers:
		own = code[number - 1]
		if own is not None and own != "#":
			# Code on the marker's own line: the marker is part of it.
			problems[number] = "the marker shares its line with code"
			continue
		before, shown_before = code_before(number)
		after, shown_after = code_after(number)
		if before is None or before == "#":
			before = None
		if after is None or after == "#":
			after = None
		why = None
		if before is not None:
			if OPEN_END_RE.search(before):
				why = f"the code before it ends in the middle: {shown_before[-50:]!r}"
			elif before.endswith(":") and not before.endswith("::") \
					and "?" in before:
				why = f"it sits inside a ?: after {shown_before[-50:]!r}"
			elif CONTROL_RE.match(before) or re.search(r"(^|\W)(else|do)$",
					before):
				why = f"it splits {shown_before[:60]!r} from its body"
		if why is None and after is not None and OPEN_START_RE.match(after) \
				and not (after.startswith(":") and before is not None
					and before.endswith(")")):
			why = f"the code after it starts in the middle: {shown_after[:50]!r}"
		if why is not None:
			problems[number] = why

	# A snippet opens or closes a bracket that the other side closes.
	open_line = 0
	for number in markers:
		line = lines[number - 1]
		if SNIPPET_BEGIN in line and not open_line:
			open_line = number
		elif SNIPPET_END in line and open_line:
			balance = bracket_balance(code[open_line:number - 1])
			if balance is not None and any(balance.values()):
				closer = {"(": ")", "[": "]"}
				which = ", ".join(f"{abs(count)} unmatched "
					f"'{bracket if count > 0 else closer[bracket]}'"
					for bracket, count in balance.items() if count)
				for marker in (open_line, number):
					problems.setdefault(marker, f"the snippet on lines "
						f"{open_line}-{number} is not balanced: {which}")
			block = snippet_block_problem(lines, code, open_line + 1,
				number - 1)
			if block is not None:
				for marker in (open_line, number):
					problems.setdefault(marker, f"the snippet on lines "
						f"{open_line}-{number} is not whole blocks: {block}")
			open_line = 0
	return sorted(problems.items())


def placement_files(path: str) -> bool:
	return extension(path) in PLACEMENT_EXTENSIONS


def check_snippet_placement(report: Report, blobs: Blobs, merge_base: str,
		head: str, changes: list["Change"]) -> None:
	"""Markers that the pull request adds or moves, in C and C++ files.

	A marker counts when its line, or the code line just before or after
	it, is new or changed, so an old marker in code nobody touches does not
	block a pull request.
	"""
	name = "snippet-placement"
	for change in changes:
		path = change.path
		if change.status == "D" or path.startswith("haiku/") \
				or not placement_files(path):
			continue
		data = blobs.get(head, path)
		if data is None or is_binary(data):
			continue
		text = decode(data)
		if SNIPPET_BEGIN not in text and SNIPPET_END not in text:
			continue
		report.count(name)
		lines = split_lines(text)
		problems = snippet_placement(lines)
		if not problems:
			continue
		origin = change.old_path
		if origin is not None and blobs.exists(merge_base, origin):
			added = set(added_lines(f"{merge_base}:{origin}", f"{head}:{path}",
				keep_moved=True))
		else:
			added = set(range(1, len(lines) + 1))
		code = c_code_text(lines)
		for number, why in problems:
			# The marker itself, or the code next to it, is new: a marker
			# moved, or code moved past it, counts too.
			first = number
			while first > 1 and code[first - 2] is None:
				first -= 1
			last = number
			while last < len(lines) and code[last] is None:
				last += 1
			if any(n in added for n in range(first - 1, last + 2)):
				report.add("FAIL", name, path, number,
					f"{PLACEMENT_MESSAGE}; {why}")


def list_snippet_placement(rev: str) -> int:
	"""Print every marker in distro/ at REV that is inside a statement."""
	blobs = Blobs()
	paths = [p for p in decode(git("ls-tree", "-r", "--name-only", rev, "--",
		"distro")).splitlines() if placement_files(p)]
	files = 0
	total = 0
	for path in paths:
		data = blobs.get(rev, path)
		if data is None or is_binary(data):
			continue
		text = decode(data)
		if SNIPPET_BEGIN not in text and SNIPPET_END not in text:
			continue
		problems = snippet_placement(split_lines(text))
		if problems:
			files += 1
			total += len(problems)
		for number, why in problems:
			print(f"{path}:{number}: {why}")
	blobs.close()
	print(f"INFO snippet-placement: {total} markers in {files} files of distro/ "
		f"at {rev} (listed only, nothing fails)")
	return 0


# Haiku style on the lines a pull request adds to R5's and Haiku's C and C++
# (CONTRIBUTING.md, "Checks on a pull request"). Someone else's code keeps
# its own style.
STYLE_EXTENSIONS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx"}
STYLE_SKIP_PREFIXES = (
	"distro/mesa/", "distro/graphics/libdrm-r5/", "distro/skia/",
	"distro/wpa_supplicant/", "distro/ntfsresize/",
	"distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/",
	"distro/rest/src/add-ons/kernel/file_systems/ntfs/utils/",
)
# Headers a script writes (AGENTS.md: never edited by hand).
GENERATED_HEADERS = {
	"distro/app_server/compositor/compositor_shaders.h",
	"distro/graphics/src/add-ons/accelerants/radeon_hd/gfx9_compute_shader.h",
}
HAIKU_MIT_RE = re.compile(r"Distributed under the terms of the MIT License",
	re.IGNORECASE)
CHECKSTYLE_DIR = pathlib.Path(__file__).resolve().parent / "haiku-checkstyle"
_haiku_rules = None


def haiku_style_rules() -> dict[str, "re.Pattern"]:
	"""cppRules of Haiku's checkstyle.py, the copy in scripts/haiku-checkstyle.

	The module runs its command line when it is loaded, so it is loaded
	with "--help" as its arguments and its output thrown away.
	"""
	global _haiku_rules
	if _haiku_rules is None:
		import contextlib
		import io
		import warnings
		saved_argv = sys.argv
		sys.path.insert(0, str(CHECKSTYLE_DIR))
		sys.argv = ["checkstyle.py", "--help"]
		try:
			spec = importlib.util.spec_from_file_location("haiku_checkstyle",
				CHECKSTYLE_DIR / "checkstyle.py")
			module = importlib.util.module_from_spec(spec)
			with warnings.catch_warnings(), \
					contextlib.redirect_stdout(io.StringIO()):
				# Its patterns are not raw strings ("\(" and the like).
				warnings.simplefilter("ignore")
				spec.loader.exec_module(module)
		finally:
			sys.argv = saved_argv
			sys.path.remove(str(CHECKSTYLE_DIR))
		_haiku_rules = {name.replace("&gt;", ">").replace("&lt;", "<"): rule
			for name, rule in module.cppRules.items()}
	return _haiku_rules


def style_checked(path: str, lines: list[str], haiku_copy: bool) -> bool:
	"""Is this an R5 or Haiku C/C++ file under distro/?"""
	if not path.startswith(code_root) or extension(path) not in STYLE_EXTENSIONS:
		return False
	if path.startswith(THIRD_PARTY_DIRS + STYLE_SKIP_PREFIXES) \
			or "/third_party/" in path:
		return False
	# A header a script writes is never written by hand, so it has no hand
	# style to check. Only the listed ones, and only while they still say
	# so: a file cannot opt out by the words alone.
	if path in GENERATED_HEADERS \
			and "Do not edit by hand" in "\n".join(lines[:HEADER_LINES]):
		return False
	if haiku_copy or foreign_owner(lines) is None:
		return True
	# Someone else's header: Haiku's files say "MIT License"; a BSD, ISC or
	# GPL file from elsewhere keeps its own style.
	header = "\n".join(lines[:HEADER_LINES])
	return bool(HAIKU_MIT_RE.search(header))


def mask_comments_and_strings(text: str) -> str:
	"""The text with comments, string contents and #include names hidden.

	Haiku's checkstyle has a TODO to ignore its rules in comments; this
	does that without changing the checker. Every hidden character becomes
	"_", so lengths, columns and line numbers stay; a "//" keeps its next
	character for the rule "Missing space at comment start".
	"""
	out = list(text)
	i = 0
	n = len(text)
	line_start = True
	while i < n:
		ch = text[i]
		if ch == "\n":
			line_start = True
			i += 1
			continue
		if line_start and ch in " \t":
			i += 1
			continue
		if line_start and text.startswith("#", i):
			match = re.match(r"#[ \t]*include[ \t]*([<\"][^\n]*)", text[i:])
			if match:
				for k in range(i + match.start(1), i + match.end(1)):
					out[k] = "_"
		line_start = False
		if text.startswith("//", i):
			end = text.find("\n", i)
			end = n if end < 0 else end
			for k in range(i + 3, end):
				if out[k] != "\r":
					out[k] = "_"
			i = end
			continue
		if text.startswith("/*", i):
			end = text.find("*/", i + 2)
			end = n if end < 0 else end + 2
			for k in range(i, end):
				if text[k] not in "\r\n":
					out[k] = "_"
			i = end
			continue
		if ch in "\"'":
			k = i + 1
			while k < n and text[k] != ch and text[k] != "\n":
				if text[k] == "\\" and k + 1 < n and text[k + 1] != "\n":
					out[k] = out[k + 1] = "_"
					k += 2
					continue
				out[k] = "_"
				k += 1
			i = k + 1
			continue
		i += 1
	return "".join(out)


RETURN_TYPE_RE = re.compile(r"^(?!\s*return\b)[\w:<>,\s]*[\w>][*&\s]*[*&]$")
BLOCK_NOT_FUNCTION_RE = re.compile(r"(\bextern\s+\"_*\"|\bnamespace\b[\w\s:]*)$")


def closes_function(masked: str, brace: int) -> bool:
	"""Whether the "}" at masked[brace] can end a function body.

	A "}" with more on its line ("} name;" of a typedef, "};", "} // x")
	does not, and neither does the "}" of an extern "C" or namespace block.
	"""
	end = masked.find("\n", brace)
	end = len(masked) if end < 0 else end
	if masked[brace + 1:end].strip():
		return False
	depth = 0
	for k in range(brace, -1, -1):
		ch = masked[k]
		if ch == "}":
			depth += 1
		elif ch == "{":
			depth -= 1
			if depth == 0:
				start = masked.rfind("\n", 0, k) + 1
				head = masked[start:k].rstrip()
				if not head:
					# "{" on its own line: the header is the line above.
					prev = masked.rfind("\n", 0, max(start - 1, 0)) + 1
					head = masked[prev:max(start - 1, 0)].rstrip()
				return not BLOCK_NOT_FUNCTION_RE.search(head)
	return True


def haiku_style_findings(text: str, added: set[int],
		crlf_ok: bool = False) -> list[tuple[int, str]]:
	"""Haiku checkstyle matches that start on an added line.

	The rules run on the text with comments and strings hidden. With
	crlf_ok (the file was CRLF already) a CR is not reported, and the
	other rules see the lines without it ("}\r" still ends a function).
	"""
	if crlf_ok:
		text = text.replace("\r\n", "\n")
	found = set()
	if crlf_ok:
		# The rules are written for LF: "}\r\n\r\n\r\n" would read as no
		# blank line after a function. Line numbers stay the same.
		text = text.replace("\r\n", "\n")
	masked = mask_comments_and_strings(text)
	for name, rule in haiku_style_rules().items():
		for match in rule.finditer(masked):
			line = text.count("\n", 0, match.start()) + 1
			if line not in added:
				continue
			if name == "Windows Line Ending" and crlf_ok:
				continue
			if name == "Missing space after control statement" \
					and match.start() > 0 \
					and re.match(r"\w", masked[match.start() - 1]):
				# "intel_gpu_switch(" is a call, not "switch (".
				continue
			if name.startswith("Lines between functions <"):
				# A comment right after a function, such as an
				# SPDX-SnippetEnd, is not the next function.
				after = text[match.end():match.end() + 2]
				if after in ("//", "/*") \
						or not closes_function(masked, match.start() - 1):
					continue
			if name == "Operator at line end" and match.group() in ("*", "&"):
				# A return type on its own line ("BView*", "const BString&")
				# is Haiku style, not an operator.
				start = masked.rfind("\n", 0, match.start()) + 1
				if RETURN_TYPE_RE.match(masked[start:match.end()]):
					continue
			shown = text[match.start():match.end()]
			found.add((line, f"{name}: {shown!r}"))
	return sorted(found)


# product-name: "Haiku" or "BeOS" as a word of its own. HaikuDepot, HaikuPorts
# and x-vnd.Haiku-... are other names and pass.
PRODUCT_RE = re.compile(r"(?<![\w.-])(?:Haiku|BeOS)(?![\w-]|\.[a-z])")
PRODUCT_ALLOW = "scripts/check-product-name-allow.tsv"
PRODUCT_EXTENSIONS = {".c", ".cc", ".cpp", ".h", ".hpp", ".rdef"}
# Taken out of a string first: the copyright of the original work.
PRODUCT_COPYRIGHT_RE = re.compile(
	r"(?:©|\(c\)|copyright)(?:[^\"\\]|\\u00a9)*|(?:the )?haiku,? inc\b\.?",
	re.IGNORECASE)
# A statement that starts with one of these is no text for a person: a log,
# a trace, or a comparison with a name that comes from outside.
PRODUCT_CODE_RE = re.compile(r"\b(?:k?dprintf|debug_printf|syslog|panic|\w*TRACE\w*"
	r"|\w*_log|\w*LOG\w*|HD(?:INFO|DEBUG|ERROR|TRACE|FATAL)|str(?:n?case)?n?cmp"
	r"|strstr|memcmp|I?FindFirst|I?Compare)\s*\(")
STRING_RE = re.compile(r"//[^\n]*|/\*.*?\*/|\"(?:[^\"\\\n]|\\.)*\""
	r"|'(?:[^'\\\n]|\\.)*'", re.S)


def product_allow_list(text: str) -> list[tuple[str, str]]:
	"""(path pattern, text) of each line: path, text, reason."""
	allowed = []
	for line in split_lines(text):
		if line.strip() and not line.startswith("#"):
			fields = line.split("\t")
			if len(fields) != 3 or not all(f.strip() for f in fields):
				raise ValueError(f"{PRODUCT_ALLOW}: not path, text and reason, "
					f"with tabs: {line!r}")
			allowed.append((fields[0], fields[1]))
	return allowed


def product_name_findings(path: str, text: str, added: set[int],
		allowed: list[tuple[str, str]]) -> list[tuple[int, str]]:
	"""(line, string) for each added string that names Haiku or BeOS."""
	names = [name for pattern, name in allowed if fnmatch.fnmatch(path, pattern)]

	def named(value: str) -> bool:
		for name in names:
			value = value.replace(name, "")
		return PRODUCT_RE.search(PRODUCT_COPYRIGHT_RE.sub("", value)) is not None

	found = []
	if path.endswith(".po"):
		english, field_name = "", ""
		for number, line in enumerate(split_lines(text), 1):
			match = re.match(r'(msgctxt|msgid|msgstr)?\s*"(.*)"$', line)
			if match is None:
				continue
			field_name = match.group(1) or field_name
			if match.group(1) == "msgid":
				english = ""
			if field_name == "msgid":
				english += match.group(2)
			elif field_name == "msgstr" and number in added \
					and named(match.group(2)) and not PRODUCT_RE.search(english):
				found.append((number, match.group(2)))
		return found

	if extension(path) not in PRODUCT_EXTENSIONS:
		return found
	statement, last = "", 0
	for match in STRING_RE.finditer(text):
		between = text[last:match.start()]
		last = match.end()
		ends = max(between.rfind(end) for end in ";{}")
		statement = between[ends + 1:] if ends >= 0 else statement + between
		value = match.group(0)
		if value[0] != '"' or statement.lstrip().startswith("#include"):
			continue
		number = text.count("\n", 0, match.start()) + 1
		if number in added and named(value) \
				and not PRODUCT_CODE_RE.search(statement):
			found.append((number, value))
	return found


def check_product_name(report: Report, blobs: Blobs, head: str, path: str,
		text: str, added: set[int]) -> None:
	report.count("product-name")
	if "Haiku" not in text and "BeOS" not in text:
		return
	allowed = product_allow_list(decode(blobs.get(head, PRODUCT_ALLOW) or b""))
	for number, value in product_name_findings(path, text, added, allowed):
		report.add("FAIL", "product-name", path, number,
			f"{value[:70]}: a person sees this name; write R5, or add the text "
			f"to {PRODUCT_ALLOW} when it really is about Haiku or BeOS")


def space_indented(line: str) -> bool:
	"""Indented with spaces, not tabs. " * text" in a block comment passes."""
	rest = line.lstrip("\t")
	if not rest.startswith(" ") or not rest.strip():
		return False
	return not re.match(r"^ \*", rest)


# Commit and pull request checks (CONTRIBUTING.md, "Checks on a pull
# request"). Only the commits of the pull request are read.
SUBJECT_MAX = 72
PORTED_FROM_RE = re.compile(r"^Ported-from:", re.IGNORECASE | re.MULTILINE)
PORTED_LICENSE_RE = re.compile(r"^Ported-from-license:",
	re.IGNORECASE | re.MULTILINE)
TESTED_HEADING_RE = re.compile(
	r"^[ \t]*(#{1,6}[ \t]*|\*\*[ \t]*|__[ \t]*)How this was tested\b",
	re.IGNORECASE | re.MULTILINE)


def pr_commits(merge_base: str, head: str) -> list[tuple[str, int, str]]:
	"""(hash, number of parents, message) of each commit of the pull request."""
	out = decode(git("log", "--format=%H%x00%P%x00%B%x01",
		f"{merge_base}..{head}"))
	commits = []
	for entry in out.split("\x01"):
		entry = entry.strip("\n")
		if not entry:
			continue
		sha, parents, message = entry.split("\x00", 2)
		commits.append((sha, len(parents.split()), message))
	return commits


def haiku_commit(sha: str) -> bool:
	"""A commit of Haiku's own history: its tree has no distro/."""
	return not git("ls-tree", "--full-tree", sha, "distro")


def check_commits(report: Report, merge_base: str, head: str,
		labels: set[str]) -> None:
	for sha, parents, message in pr_commits(merge_base, head):
		short = sha[:12]
		subject = message.split("\n", 1)[0]
		report.count("subject-length")
		if parents < 2 and len(subject) > SUBJECT_MAX \
				and not (LABEL_UPSTREAM in labels and haiku_commit(sha)):
			report.add("FAIL", "subject-length", f"commit {short}", 0,
				f"the subject has {len(subject)} characters, at most "
				f"{SUBJECT_MAX}: {subject!r}")
		report.count("ported-from-pair")
		has_from = bool(PORTED_FROM_RE.search(message))
		has_license = bool(PORTED_LICENSE_RE.search(message))
		if has_from != has_license:
			present, missing = (("Ported-from:", "Ported-from-license:")
				if has_from else ("Ported-from-license:", "Ported-from:"))
			report.add("FAIL", "ported-from-pair", f"commit {short}", 0,
				f"has {present} without {missing}; code from another project "
				"names both its source and its licence (AGENTS.md, Licensing)")


def check_tested_section(report: Report, body: str | None) -> None:
	name = "tested-section"
	if body is None:
		report.notes.append(f"{name}: skipped, no pull request body "
			"(set PR_BODY to check one)")
		return
	report.count(name)
	if not TESTED_HEADING_RE.search(body):
		report.add("FAIL", name, "pull request body", 0, "the body needs a "
			"section headed \"How this was tested\" (a heading or a bold line)")


# #pragma mark - review rules


# Review rules a script can check (docs/REVIEW-RULES.md). The per-line rules
# look only at the lines a pull request adds to R5's and Haiku's C and C++
# under distro/, like haiku-style. All are warnings, except
# review-generated-line, the owner's rule. The rule numbers are those of
# docs/REVIEW-RULES.md.
REVIEW_CHECKS = (
	"review-assign-in-condition", "review-null-before-delete",
	"review-return-parens", "review-dead-code", "review-compare-result",
	"review-bautolock", "review-kernel-stack", "review-return-address",
	"review-new-file-license",
	"review-pr-size", "review-pr-title", "review-generated-line",
)
REVIEW_FILE_CHECKS = REVIEW_CHECKS[:8]
# A name, a member or an element: a, a.b, a->b, a[i]. ">" only as part of
# "->", so "a >= b" is a comparison, not a name.
LVALUE = r"[A-Za-z_](?:[\w.\[\]]|->)*"
# R12 checks if conditions only: an assignment inside a while condition
# ("while ((c = getc(f)) != EOF)") is a common idiom that Haiku's
# guidelines only advise against, so the reviewer judges it.
ASSIGN_IN_CONDITION_RE = re.compile(
	rf"\bif\s*\(\s*\(?\s*{LVALUE}\s*=(?!=)")
# R13: "if (p)", "if (p != NULL)" or "if (p != nullptr)", alone, with the
# statement on the same line, or with a brace.
NULL_CHECK_RE = re.compile(
	rf"^\s*if\s*\(\s*({LVALUE})\s*(?:!=\s*(?:NULL|nullptr)\s*)?\)\s*"
	r"(\{\s*)?(?P<rest>.*)$")
RELEASE_RE = r"(?:delete(?:\s*\[\s*\])?\s+{0}|free\s*\(\s*{0}\s*\))\s*;\s*$"
RETURN_RE = re.compile(r"^\s*return\s*\(")
DEAD_IF0_RE = re.compile(r"^\s*#\s*if\s+0\b")
DEAD_PRINT_RE = re.compile(
	r"^\s*//\s*(printf|fprintf|dprintf|syslog|TRACE|PRINT|debug_printf)\s*\(")
DEAD_STATEMENT_RE = re.compile(
	r"^\s*//\s*[A-Za-z_][\w.\->:\[\]]*\s*(\(.*\)|[+\-*/|&]?=\s*[^=].*)\s*;\s*$")
COMPARE_FUNCTIONS_RE = re.compile(
	r"\b(strcmp|strncmp|strcasecmp|strncasecmp|memcmp)\s*\(")
CONDITION_RE = re.compile(r"\b(if|while)\s*\(")
BAUTOLOCK_RE = re.compile(r"\bBAutolock\b")
# R17: the reply address of a BMessage is whatever the sender set, so it
# never says who sent it (AGENTS.md, LibR5; docs/LIBR5.md, "Admin requests").
# A messenger taken from it ("BMessenger sender = m->ReturnAddress();",
# "BMessenger sender(m->ReturnAddress());") counts the same.
RETURN_ADDRESS_TEAM_RE = re.compile(
	r"\bReturnAddress\s*\(\s*\)\s*\.\s*Team\s*\("
	# A call, not its declaration ("bool IsSourceRemote() const;").
	r"|(?:->|\.|[!(&|=]\s*)IsSourceRemote\s*\(")
RETURN_ADDRESS_NAME_RES = (
	re.compile(r"\b([A-Za-z_]\w*)\s*=\s*[^;=]*\bReturnAddress\s*\(\s*\)\s*;"),
	re.compile(r"\bBMessenger\s+([A-Za-z_]\w*)\s*[({]\s*[^;]*"
		r"\bReturnAddress\s*\(\s*\)\s*[)}]"),
)
# R7: a local array in a function body. The type may be several words
# ("unsigned long", "struct foo") and the name may have stars before it.
STACK_ARRAY_RE = re.compile(
	r"^\s+(?!static\b|extern\b|return\b|typedef\b|delete\b|case\b|goto\b)"
	r"(?:const\s+|volatile\s+)*"
	r"(?P<type>(?:(?:struct|union|enum)\s+)?(?:(?:unsigned|signed)\s+)?"
	r"(?:long\s+)?[A-Za-z_]\w*)"
	r"(?P<stars>(?:\s*\*)+\s*|\s+)(?:const\s+)?"
	r"(?P<name>[A-Za-z_]\w*)\s*\[\s*(?P<size>[^\]]+?)\s*\]"
	r"(?:\s*\[\s*(?P<size2>[^\]]+?)\s*\])?\s*(=.*)?;")
# Bytes per element of the common types; an unknown type (a struct) counts
# as 4, so the size given is a lower bound.
TYPE_SIZES = {
	"char": 1, "signed char": 1, "unsigned char": 1, "uchar": 1, "bool": 1,
	"int8": 1, "uint8": 1, "int8_t": 1, "uint8_t": 1,
	"short": 2, "unsigned short": 2, "int16": 2, "uint16": 2, "int16_t": 2,
	"uint16_t": 2, "wchar_t": 4,
	"int": 4, "unsigned": 4, "unsigned int": 4, "signed int": 4, "uint": 4,
	"int32": 4, "uint32": 4, "int32_t": 4, "uint32_t": 4, "float": 4,
	"status_t": 4, "port_id": 4, "team_id": 4, "thread_id": 4, "area_id": 4,
	"sem_id": 4, "dev_t": 4, "mode_t": 4, "uid_t": 4, "gid_t": 4,
	"long": 8, "unsigned long": 8, "long long": 8, "unsigned long long": 8,
	"int64": 8, "uint64": 8, "int64_t": 8, "uint64_t": 8, "double": 8,
	"size_t": 8, "ssize_t": 8, "off_t": 8, "ino_t": 8, "addr_t": 8,
	"phys_addr_t": 8, "generic_addr_t": 8, "bigtime_t": 8, "intptr_t": 8,
	"uintptr_t": 8, "iovec": 16, "generic_io_vec": 16, "physical_entry": 16,
}
POINTER_SIZE = 8
# Haiku constants that are large enough to matter on a kernel stack.
LARGE_SIZE_NAMES = {"B_PAGE_SIZE": 4096, "PAGE_SIZE": 4096,
	"B_PATH_NAME_LENGTH": 1024, "PATH_MAX": 1024, "MAXPATHLEN": 1024,
	"B_FILE_NAME_LENGTH": 256, "NAME_MAX": 256, "B_OS_NAME_LENGTH": 32}
KERNEL_STACK_LIMIT = 512
PR_SIZE_NOTE = 400
PR_SIZE_WARN = 1000
# Not reviewed line by line: someone else's code, firmware, catalogs,
# generated tables and package lists.
PR_SIZE_SKIP = ("distro/third_party/", "distro/fonts/", "distro/firmware/",
	"distro/catalogs/", "distro/packages/", "tracker/", "distro/spelling/")
# "Area - what the user gets": an area of up to 40 characters (an app name
# such as "urlwrapper" may be lower case), then a hyphen, en or em dash.
PR_TITLE_RE = re.compile(r"^[A-Za-z0-9][^\n]{0,40}? [-\u2013\u2014] \S")
# R4: the attribution line on a line of its own: "Generated with Claude
# Code", "Generated by [Claude Code](...)", with any spacing, marks or a
# list marker before it and up to 120 characters after it; or a line that
# starts with the robot emoji and says Generated or Claude Code. A quote
# mark before it makes it a mention, not the line. generated_line_text()
# first takes out what GitHub does not show as text, see there. Every step
# is linear in the length of the text, so no body or commit message can
# make the required check slow.
GENERATED_PREFIX_RE = re.compile(
	"[^\\w\"'`\u2018\u2019\u201c\u201d\U0001f916]*")
GENERATED_WORDS_RE = re.compile(
	r"Generated\s+(?:with|by)\s+(?:\[\s*)?Claude\s+Code\b\s*\]?"
	r"(?:\([^)]*\))?.{0,120}$", re.IGNORECASE)
GENERATED_EMOJI_WORDS_RE = re.compile(r"\b(?:Generated|Claude\s+Code)\b",
	re.IGNORECASE)
ZERO_WIDTH_RE = re.compile("[\u00ad\u200b-\u200f\u2060\ufeff]")
# A Markdown container marker: a quote marker (group 1) or a list marker.
CONTAINER_RE = re.compile(
	r" {0,3}(?:(>)[ \t]?|[-*+](?:[ \t]+|$)|\d{1,9}[.)](?:[ \t]+|$))")
QUOTE_RE = re.compile(r" {0,3}>[ \t]?")
FENCE_RE = re.compile(r" {0,3}(`{3,}|~{3,})(.*)$")
TAG_RE = re.compile(r"<[^<>\n]*>")
LINK_RE = re.compile(r"\[([^\[\]\n]*)\]\([^()\n]*\)")
EMPHASIS_RE = re.compile(r"[*_~]+")
SPDX_ID_RE = re.compile(r"SPDX-License-Identifier:\s*([^\s*/]+)")


def record_lines(masked: list[str]) -> list[bool]:
	"""For each line: is its start inside the body of a struct, class or
	union (a member declaration), and not inside a function body?

	A brace opens a record when the text before it, back to the previous
	";", "{" or "}", names struct, class or union and has no "(" or "=";
	it opens code when that text ends in ")" (a function or a condition),
	else, do or try, or when it is already inside code."""
	result = []
	stack: list[str] = []
	header = ""
	for line in masked:
		result.append(bool(stack) and stack[-1] == "record")
		for ch in line:
			if ch == "{":
				text = header.strip()
				inside_code = "code" in stack
				if re.search(r"\b(struct|class|union)\b", text) \
						and "(" not in text and "=" not in text:
					kind = "record"
				elif re.search(r"(\)|\belse|\bdo|\btry)\s*(const\b\s*)?"
						r"(noexcept\b\s*)?(override\b\s*)?$", text) \
						or (inside_code and "=" not in text):
					kind = "code"
				else:
					kind = "other"
				stack.append(kind)
				header = ""
			elif ch == "}":
				if stack:
					stack.pop()
				header = ""
			elif ch == ";":
				header = ""
			else:
				header += ch
		header += " "
	return result


def small_arithmetic(text: str) -> int | None:
	"""The value of an array length such as "1024 + 1" or "(4 * 256)":
	integers with +, - and *, nothing else."""
	# A length of 200 characters is not a plain array size; deep nesting
	# or a NUL byte must not crash the check.
	if len(text) > 200:
		return None
	try:
		tree = ast.parse(text.strip(), mode="eval")
	except (SyntaxError, ValueError, RecursionError, MemoryError):
		return None

	def value(node):
		if isinstance(node, ast.Constant) and isinstance(node.value, int) \
				and not isinstance(node.value, bool):
			return node.value
		if isinstance(node, ast.BinOp) \
				and isinstance(node.op, (ast.Add, ast.Sub, ast.Mult)):
			left, right = value(node.left), value(node.right)
			if left is None or right is None:
				return None
			if isinstance(node.op, ast.Add):
				return left + right
			if isinstance(node.op, ast.Sub):
				return left - right
			return left * right
		return None

	try:
		return value(tree.body)
	except (RecursionError, MemoryError):
		return None


def array_bytes(match: "re.Match") -> int | None:
	"""The size of the array a STACK_ARRAY_RE match declares, or None when
	its length is not a number or a known constant."""
	def length(text: str | None) -> int | None:
		if text is None:
			return 1
		for name, value in LARGE_SIZE_NAMES.items():
			text = re.sub(rf"\b{name}\b", str(value), text)
		return small_arithmetic(text)

	first, second = length(match.group("size")), length(match.group("size2"))
	if first is None or second is None:
		return None
	if "*" in match.group("stars"):
		element = POINTER_SIZE
	else:
		type_name = re.sub(r"\s+", " ", match.group("type"))
		element = TYPE_SIZES.get(type_name, 4)
	return first * second * element


def compare_result_unchecked(lines: list[str], index: int) -> bool:
	"""A strcmp() and friends on lines[index] used as a boolean in an if or
	while: negated ("!strcmp(...)", also after && or ||), or not followed by
	a comparison. Haiku breaks a long condition before the operator, so
	when nothing follows the call on its line the next line counts."""
	code = lines[index]
	condition = CONDITION_RE.search(code)
	# A condition broken over lines: this line starts with && or ||
	# (Haiku's way), or the line before ends with one.
	continuation = condition is None and (
		re.match(r"^\s*(&&|\|\|)", code) is not None
		or (index > 0 and re.search(r"(&&|\|\|)\s*$", lines[index - 1])
			is not None))
	if condition is None and not continuation:
		return False
	start = condition.end() if condition else 0
	for match in COMPARE_FUNCTIONS_RE.finditer(code, start):
		before = code[:match.start()].rstrip()
		if before.endswith("!"):
			return True
		if not re.search(r"(\(|&&|\|\|)$", before):
			continue
		depth = 0
		rest = None
		for i in range(match.end() - 1, len(code)):
			if code[i] == "(":
				depth += 1
			elif code[i] == ")":
				depth -= 1
				if depth == 0:
					rest = code[i + 1:].strip()
					break
		if rest is None:
			continue
		if rest == "" and index + 1 < len(lines):
			rest = lines[index + 1].strip()
		if not re.match(r"(==|!=|<|>)", rest):
			return True
	return False


def null_before_release(masked: list[str], index: int) -> bool:
	"""R13 at masked[index]: "if (p)" or "if (p != NULL)" (or nullptr) whose
	only statement deletes or frees p, with no else after it. Three forms:
	the statement on the same line, on the next line, or in braces."""
	match = NULL_CHECK_RE.match(masked[index])
	if match is None:
		return False
	release = re.compile(RELEASE_RE.format(re.escape(match.group(1))))
	brace = match.group(2) is not None
	rest = match.group("rest").strip()

	def next_code(i: int) -> tuple[int, str]:
		while i < len(masked) and masked[i].strip() == "":
			i += 1
		return i, masked[i].strip() if i < len(masked) else ""

	if brace:
		if rest:
			# "if (p) { delete p; }" on one line
			one = re.fullmatch(r"(.*?)\}\s*(.*)", rest)
			if one is None or not release.match(one.group(1).strip()) \
					or one.group(2).startswith("else"):
				return False
			i, after = next_code(index + 1)
			return not after.startswith("else")
		i, statement = next_code(index + 1)
		if not release.match(statement):
			return False
		i, closing = next_code(i + 1)
		if not closing.startswith("}"):
			return False
		if closing[1:].strip().startswith("else"):
			return False
		i, after = next_code(i + 1)
		return not after.startswith("else")
	if rest:
		if not release.match(rest):
			return False
		i, after = next_code(index + 1)
		return not after.startswith("else")
	i, statement = next_code(index + 1)
	if not release.match(statement):
		return False
	i, after = next_code(i + 1)
	return not after.startswith("else")


def review_rule_findings(path: str, text: str, added: set[int]) \
		-> list[tuple[str, int, str]]:
	"""(check, line, message) for the review rules on the added lines."""
	found = []
	lines = text.split("\n")
	masked = mask_comments_and_strings(text).split("\n")
	# R7 only for kernel code, and not in headers: a header declares types,
	# whose arrays are per-object buffers, not stack.
	stack_rule = "/kernel/" in path and not path.endswith((".h", ".hpp", ".hh"))
	members = record_lines(masked) if stack_rule else []
	# R17: names of messengers taken from ReturnAddress() in this file.
	reply_names = set()
	for line in masked:
		for name_re in RETURN_ADDRESS_NAME_RES:
			reply_names.update(name_re.findall(line))
	reply_team_re = re.compile(r"\b(?:" + "|".join(sorted(reply_names))
		+ r")\s*\.\s*Team\s*\(") if reply_names else None

	def add(check, number, message):
		found.append((check, number, message))

	for number in sorted(added):
		if number > len(lines):
			continue
		raw = lines[number - 1].rstrip("\r")
		code = masked[number - 1] if number <= len(masked) else raw

		if ASSIGN_IN_CONDITION_RE.search(code):
			add("review-assign-in-condition", number, "R12: assignment inside "
				"an if condition; assign on its own line first (Haiku coding "
				"guidelines)")

		if null_before_release(masked, number - 1):
			add("review-null-before-delete", number, "R13: delete and "
				"free() accept NULL; drop the check (Haiku coding "
				"guidelines)")

		if RETURN_RE.match(code):
			stripped = code.strip()
			open_at = stripped.index("(")
			depth = 0
			closes_at = None
			for index in range(open_at, len(stripped)):
				if stripped[index] == "(":
					depth += 1
				elif stripped[index] == ")":
					depth -= 1
					if depth == 0:
						closes_at = index
						break
			if closes_at is not None and stripped[closes_at + 1:].strip() == ";":
				add("review-return-parens", number, "R14: no parentheses "
					"around a return value (Haiku coding guidelines)")

		if DEAD_IF0_RE.match(raw) or DEAD_PRINT_RE.match(raw) \
				or (DEAD_STATEMENT_RE.match(raw) and "SPDX" not in raw):
			add("review-dead-code", number, "R10: commented-out or #if 0 code; "
				"remove it, git keeps the history (Haiku coding guidelines)")

		if compare_result_unchecked(masked, number - 1):
			add("review-compare-result", number, "R15: compare the result "
				"explicitly, as in strcmp(a, b) == 0 (Haiku: always use "
				"boolean conditions)")

		if BAUTOLOCK_RE.search(code):
			add("review-bautolock", number, "R16: use the AutoLock template, "
				"not BAutolock (Haiku coding guidelines)")

		if RETURN_ADDRESS_TEAM_RE.search(code) or (reply_names
				and reply_team_re.search(code)):
			add("review-return-address", number, "R17: the reply address "
				"is the sender's choice, not who sent the message; decide "
				"who sent a request through r5_admin_send() and the admin "
				"port (docs/LIBR5.md, \"Admin requests\"). Fine for a log "
				"line or a reply")

		if stack_rule and not members[number - 1]:
			match = STACK_ARRAY_RE.match(code)
			# fName is a member by Haiku's naming, also out of a class body.
			if match and not re.match(r"f[A-Z]", match.group("name")):
				size = array_bytes(match)
				if size is not None and size >= KERNEL_STACK_LIMIT:
					add("review-kernel-stack", number, f"R7: at least {size} "
						"bytes on the kernel stack; allocate it, or use a "
						"static or per-object buffer (kernel stacks are small)")
	return found


def check_review_rules(report: Report, path: str, text: str,
		added: set[int]) -> None:
	for name in REVIEW_FILE_CHECKS:
		report.count(name)
	# The review rules are advice: an error in one of them must never stop
	# the required check.
	try:
		found = review_rule_findings(path, text, added)
	except Exception as error:
		report.add("WARN", "review-rules", path, 0, "the review rules "
			f"could not read this file ({type(error).__name__}: {error}); "
			"please report it")
		return
	for check, number, message in found:
		report.add("WARN", check, path, number, message)


def check_new_file_license(report: Report, path: str, lines: list[str]) -> None:
	"""R2: a new file of R5's own (not under third_party, not a copy, no
	third-party-import label) is MIT, whatever its type."""
	report.count("review-new-file-license")
	match = SPDX_ID_RE.search("\n".join(lines[:HEADER_LINES]))
	if match and match.group(1) != "MIT":
		report.add("WARN", "review-new-file-license", path, 1,
			f"R2: new file under {match.group(1)}; new R5 code is MIT "
			"(AGENTS.md, Licensing). Fine for code taken from elsewhere: say "
			"so in the pull request, or use the label third-party-import")


def changed_line_counts(merge_base: str, head: str) -> dict[str, int]:
	"""Added plus deleted lines per path; binary files are left out."""
	out = git("diff", "--numstat", "-z", "--no-renames", "--no-color",
		"--ignore-cr-at-eol", merge_base, head)
	counts = {}
	for entry in out.decode("utf-8", "surrogateescape").split("\0"):
		fields = entry.split("\t")
		if len(fields) == 3 and fields[0] != "-":
			counts[fields[2]] = int(fields[0]) + int(fields[1])
	return counts


def strip_comments(line: str, in_comment: bool) -> tuple[str, bool]:
	"""line without HTML comments, and whether one is still open after it."""
	out = []
	pos = 0
	while True:
		if in_comment:
			end = line.find("-->", pos)
			if end < 0:
				return "".join(out), True
			pos = end + 3
			in_comment = False
		start = line.find("<!--", pos)
		if start < 0:
			out.append(line[pos:])
			return "".join(out), False
		out.append(line[pos:start])
		pos = start + 4
		in_comment = True


def generated_line_text(text: str) -> str:
	"""The text R4 looks at, a line per line GitHub shows as text.

	Lines end at \\r\\n, \\r or \\n. Left out: quote blocks and fenced code,
	where the words are quoted rather than written, and HTML comments, also
	across lines. Taken out of the lines that stay: quote and list markers,
	HTML tags, link targets ([text](url) becomes text), entities (decoded),
	zero-width characters and the emphasis marks *, _ and ~.

	A fence is found after its quote and list markers, with at most three
	spaces of indent; a backtick fence's info string has no backtick (else
	it is inline code); a fence closes on the same character, at least as
	long, followed by nothing but spaces. Fenced code has no lazy
	continuation: a line with fewer quote markers than the opener, or less
	indent than its list item, ends the fence and is read as text."""
	kept = []
	fence = None	# (character, length, quote markers, list indent)
	in_comment = False
	for line in text.replace("\r\n", "\n").replace("\r", "\n").split("\n"):
		if fence is not None:
			pos = 0
			quotes = 0
			while quotes < fence[2]:
				match = QUOTE_RE.match(line, pos)
				if match is None:
					break
				pos = match.end()
				quotes += 1
			rest = line[pos:]
			indent = len(rest) - len(rest.lstrip(" "))
			if quotes == fence[2] and (not rest.strip() or indent >= fence[3]):
				marker = FENCE_RE.match(rest, min(indent, fence[3]))
				if marker and marker.group(1)[0] == fence[0] \
						and len(marker.group(1)) >= fence[1] \
						and marker.group(2).strip() == "":
					fence = None
				continue
			# The container ended, and the fence with it.
			fence = None

		line, in_comment = strip_comments(line, in_comment)
		pos = 0
		quotes = 0
		indent = 0
		while True:
			match = CONTAINER_RE.match(line, pos)
			if match is None or match.end() == pos:
				break
			if match.group(1):
				quotes += 1
				indent = 0
			else:
				indent += match.end() - pos
			pos = match.end()
		marker = FENCE_RE.match(line, pos)
		if marker and not (marker.group(1)[0] == "`"
				and "`" in marker.group(2)):
			fence = (marker.group(1)[0], len(marker.group(1)), quotes, indent)
			continue
		if quotes:
			continue
		inner = LINK_RE.sub(r"\1", TAG_RE.sub("", line[pos:]))
		inner = ZERO_WIDTH_RE.sub("", html.unescape(inner))
		kept.append(EMPHASIS_RE.sub("", inner))
	return "\n".join(kept)


def has_generated_line(text: str) -> bool:
	"""Whether text has the attribution line R4 forbids."""
	for line in generated_line_text(text).split("\n"):
		rest = line[GENERATED_PREFIX_RE.match(line).end():]
		if rest.startswith("\U0001f916"):
			if GENERATED_EMOJI_WORDS_RE.search(rest):
				return True
		elif GENERATED_WORDS_RE.match(rest):
			return True
	return False


def check_pr_shape(report: Report, merge_base: str, head: str,
		body: str | None, title: str | None, labels: set[str]) -> None:
	"""Size, title and the owner's "no Generated with" rule. An error in
	one of them is a warning, never a crash of the required check."""
	try:
		check_pr_size_and_title(report, merge_base, head, title)
	except GitError:
		raise
	except Exception as error:
		report.add("WARN", "review-rules", "pull request", 0, "R1/R3 could "
			f"not be checked ({type(error).__name__}: {error}); please report it")

	report.count("review-generated-line")
	texts = [("pull request body", body or "")]
	# Someone else's history is brought in as it is.
	if not labels & {LABEL_THIRD_PARTY, LABEL_UPSTREAM}:
		texts += [(f"commit {sha[:12]}", message)
			for sha, _parents, message in pr_commits(merge_base, head)]
	for where, text in texts:
		try:
			found = has_generated_line(text)
		except Exception as error:
			report.add("WARN", "review-rules", where, 0, "R4 could not be "
				f"checked ({type(error).__name__}: {error}); please report it")
			continue
		if found:
			report.add("FAIL", "review-generated-line", where, 0,
				"R4: remove the \"Generated with Claude Code\" line (owner "
				"rule, 4 Dec 2026); a Co-Authored-By trailer is fine")


def check_pr_size_and_title(report: Report, merge_base: str, head: str,
		title: str | None) -> None:
	report.count("review-pr-size")
	total = 0
	for path, count in changed_line_counts(merge_base, head).items():
		if not path.startswith(PR_SIZE_SKIP + ("haiku/",)):
			total += count
	if total > PR_SIZE_WARN:
		report.add("WARN", "review-pr-size", "pull request", 0,
			f"R1: {total} changed lines (added plus removed) that a reviewer "
			f"reads (more than {PR_SIZE_WARN}); split it, or say in the body "
			"why it cannot be split and which parts to read first")
	elif total > PR_SIZE_NOTE:
		report.notes.append(f"review-pr-size: {total} changed lines (added "
			f"plus removed); over {PR_SIZE_NOTE}, the body should say why it "
			"is not smaller (R1)")

	if title is not None:
		report.count("review-pr-title")
		if not PR_TITLE_RE.match(title):
			report.add("WARN", "review-pr-title", "pull request title", 0,
				f"R3: {title!r} is not \"Area - what the user gets\", for "
				"example \"Disks - USB sticks open without a question\"")


def check(base: str, head: str, labels: set[str],
		body: str | None = None, title: str | None = None) -> Report:
	report = Report()
	merge_base = decode(git("merge-base", base, head)).strip()
	changes = changed_files(merge_base, head)
	blobs = Blobs()
	globs = reuse_globs(blobs, head)
	haiku = HaikuTree(blobs, merge_base)
	# In a partial clone (CI), fetch the haiku/ files that distro/ files may
	# copy in one request instead of one by one.
	prefetch([haiku.object_id[c] for c in (haiku.candidate(change.path)
		for change in changes if change.status != "D") if c])
	# Someone else's code brought in or updated as a whole: its own headers
	# and whitespace stay as upstream wrote them.
	license_level = "WARN" if LABEL_THIRD_PARTY in labels else "FAIL"
	added_all = numstat(merge_base, head, ignore_cr=False)
	added_real = numstat(merge_base, head, ignore_cr=True)
	whitespace = diff_check_all(merge_base, head)

	for change in changes:
		path = change.path

		# 3. Nothing under haiku/.
		touched = [p for p in {path, change.old_path} if p]
		if any(p == "haiku" or p.startswith("haiku/") for p in touched):
			report.count("haiku-tree")
			if LABEL_UPSTREAM in labels:
				continue
			report.add("FAIL", "haiku-tree", path, 0,
				"changes a file under haiku/; R5 changes go in distro/ "
				f"(an upstream merge needs the label {LABEL_UPSTREAM})")
			continue

		if change.status == "D":
			continue

		data = blobs.get(head, path)
		if data is None or is_binary(data):
			continue
		lines = split_lines(decode(data))
		head_spec = f"{head}:{path}"

		if path.startswith(THIRD_PARTY_DIRS):
			report.skipped_third_party += 1
			continue

		copied_from_haiku = False
		origin = change.old_path
		if origin is None and not r5_own(lines):
			origin = haiku.origin(path, data)
			copied_from_haiku = origin is not None
		origin_spec = f"{merge_base}:{origin}" if origin else None

		# R2 (review rule): a new file of R5's own is MIT. Under the
		# third-party-import label it is someone else's code.
		if origin is None and change.status == "A" \
				and not labels & {LABEL_THIRD_PARTY, LABEL_UPSTREAM}:
			check_new_file_license(report, path, lines)

		# 1. A new file carries an SPDX licence identifier.
		if origin is None and needs_header(path, data):
			report.count("spdx-new-file")
			sidecar_name = path + ".license"
			sidecar = blobs.get(head, sidecar_name)
			ok = has_license_id(lines) or reuse_covers(globs, path) or (
				sidecar is not None and LICENSE_ID in decode(sidecar))
			if not ok:
				report.add(license_level, "spdx-new-file", path, 1,
					"new file without an SPDX-License-Identifier in its first "
					f"{HEADER_LINES} lines (or in {os.path.basename(sidecar_name)})")

		# 2. R5 lines inside someone else's file sit in snippet blocks.
		if origin is not None and needs_header(path, data):
			owner = foreign_owner(lines)
			if owner is None and origin.startswith("haiku/"):
				owner = f"a copy of {origin}"
			if owner is not None:
				report.count("spdx-snippet")
				covered, problems = snippet_cover(lines)
				# Markers that were already broken before this change make
				# the count unreliable: warn, do not fail.
				level = license_level
				note = ""
				if problems:
					origin_data = blobs.get(merge_base, origin) or b""
					if snippet_cover(split_lines(decode(origin_data)))[1]:
						level = "WARN"
						note = "; the markers in this file were already unbalanced"
				for number, message in problems:
					report.add(level, "spdx-snippet", path, number, message + note)
				code = code_line_flags(lines, path)
				missing = [n for n in added_lines(origin_spec, head_spec)
					if n <= len(lines) and code[n - 1] and not covered[n - 1]]
				if missing:
					same = haiku_identical(haiku, path, data, head_spec,
						len(lines), head, LABEL_UPSTREAM in labels)
					missing = [n for n in missing if n not in same]
				for start, end in ranges(missing):
					where = f"line {start}" if start == end else f"lines {start}-{end}"
					report.add(level, "spdx-snippet", path, start,
						f"{where} changed outside SPDX-SnippetBegin/End "
						f"(file header: {owner[:70]}){note}")

		# 5. Haiku style and tab indentation on the added lines of R5's and
		# Haiku's C and C++. A third-party import or an upstream merge
		# brings in someone else's lines as they are.
		if not labels & {LABEL_THIRD_PARTY, LABEL_UPSTREAM} \
				and style_checked(path, lines, copied_from_haiku):
			report.count("haiku-style")
			report.count("indent-tabs")
			if origin_spec is not None:
				added = set(added_lines(origin_spec, head_spec))
			else:
				added = set(range(1, len(lines) + 1))
			base = blobs.get(merge_base, origin) if origin else None
			crlf_ok = base is not None and b"\r" in base
			for number, message in haiku_style_findings(decode(data), added,
					crlf_ok):
				report.add("FAIL", "haiku-style", path, number, message)
			spaced = [n for n in sorted(added)
				if n <= len(lines) and space_indented(lines[n - 1])]
			for start, end in ranges(spaced):
				where = f"line {start}" if start == end else f"lines {start}-{end}"
				report.add("FAIL", "indent-tabs", path, start,
					f"{where} indented with spaces; Haiku style indents with tabs")
			# 6. Review rules a script can check (docs/REVIEW-RULES.md).
			check_review_rules(report, path, decode(data), added)

		# 7. Text a person sees says R5.
		if not labels & {LABEL_THIRD_PARTY, LABEL_UPSTREAM} \
				and path.startswith(code_root) and "/tests/" not in path \
				and extension(path) in PRODUCT_EXTENSIONS | {".po"}:
			check_product_name(report, blobs, head, path, decode(data),
				set(added_lines(origin_spec, head_spec)) if origin_spec
				else set(range(1, len(lines) + 1)))

		# 4. No line-ending rewrite, and git diff --check on the changed lines.
		report.count("line-endings")
		if change.status != "A" and path in added_all and path in added_real:
			eol_only = added_all[path] - added_real[path]
			if eol_only >= EOL_MIN_LINES and eol_only > added_real[path]:
				report.add("FAIL", "line-endings", path, 0,
					f"{eol_only} lines differ only in CRLF/LF, "
					f"{added_real[path]} lines really change; keep the file's "
					"line endings")
		if extension(path) in (".patch", ".diff"):
			# A context line of a patch may end in a space by design.
			found = []
		elif copied_from_haiku:
			found = diff_check_pair(origin_spec, head_spec)
		else:
			found = whitespace.get(path, [])
		if extension(path) == ".catkeys":
			# A text may end in a space ("Error: "), and is found by it.
			found = [entry for entry in found
				if not entry[1].endswith("trailing whitespace.")]
		for number, message in found:
			report.add(license_level, "line-endings", path, number, message)

	if code_root:
		check_pebble(report, blobs, head)
		check_license_info(report, blobs, head)
		check_gpu_core(report, blobs, head)
		check_layer_inside(report, blobs, head)
		check_smap(report, blobs, head)
	check_snippet_placement(report, blobs, merge_base, head, changes)
	check_commits(report, merge_base, head, labels)
	check_tested_section(report, body)
	check_pr_shape(report, merge_base, head, body, title, labels)
	blobs.close()
	return report


def ranges(numbers: list[int]):
	start = prev = None
	for n in numbers:
		if start is None:
			start = prev = n
		elif n == prev + 1:
			prev = n
		else:
			yield start, prev
			start = prev = n
	if start is not None:
		yield start, prev


def escape_annotation(text: str) -> str:
	return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def main() -> int:
	global code_root
	parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
	parser.add_argument("base", nargs="?", help="the branch the pull request "
		"goes into, for example origin/main")
	parser.add_argument("head", nargs="?", help="the pull request, for "
		"example HEAD")
	parser.add_argument("--all", metavar="REV", nargs="?", const="HEAD",
		help="only list every SPDX snippet marker in distro/ at REV (default "
		"HEAD) that sits inside a statement; nothing fails")
	parser.add_argument("--label", action="append", default=[],
		help=f"a pull request label ({LABEL_UPSTREAM}, {LABEL_THIRD_PARTY}); "
		"may be given more than once")
	parser.add_argument("--apps", action="store_true",
		help="the current folder is a checkout of r5-apps")
	parser.add_argument("--github", action="store_true",
		help="also print GitHub Actions annotations")
	args = parser.parse_args()
	if args.apps:
		code_root = ""

	try:
		if args.all is not None:
			return list_snippet_placement(args.all)
		if args.base is None or args.head is None:
			parser.error("BASE and HEAD are needed")
		report = check(args.base, args.head, set(args.label),
			os.environ.get("PR_BODY"), os.environ.get("PR_TITLE"))
	except GitError as error:
		print(f"error: {error}", file=sys.stderr)
		return 2

	for finding in report.findings:
		where = finding.path + (f":{finding.line}" if finding.line else "")
		print(f"{finding.level} {finding.check} {where}: {finding.message}")
		if args.github:
			kind = "error" if finding.level == "FAIL" else "warning"
			line = f",line={finding.line}" if finding.line else ""
			print(f"::{kind} file={finding.path}{line},"
				f"title={finding.check}::{escape_annotation(finding.message)}")

	failed = False
	for name in ("spdx-new-file", "spdx-snippet", "haiku-tree", "line-endings",
			"pebble-one-source", "license-info", "gpu-core-neutral",
			"layer-inside", "smap",
			"snippet-placement", "haiku-style", "indent-tabs", "product-name",
			"ported-from-pair",
			"subject-length", "tested-section") + REVIEW_CHECKS:
		if not code_root and name in R5OS_ONLY_CHECKS:
			continue
		fails = sum(1 for f in report.findings
			if f.check == name and f.level == "FAIL")
		warns = sum(1 for f in report.findings
			if f.check == name and f.level == "WARN")
		files = report.checked.get(name, 0)
		state = "FAIL" if fails else "PASS"
		failed = failed or bool(fails)
		extra = f", {warns} warnings" if warns else ""
		unit = {"ported-from-pair": "commits", "subject-length": "commits",
			"tested-section": "bodies", "review-pr-size": "pull requests",
			"review-pr-title": "titles",
			"review-generated-line": "pull requests"}.get(name, "files")
		print(f"{state} {name}: {files} {unit} checked, {fails} problems{extra}")
	if report.skipped_third_party:
		print(f"INFO {report.skipped_third_party} files under "
			f"{', '.join(THIRD_PARTY_DIRS)} kept as upstream wrote them, not checked")
	for note in report.notes:
		print(f"INFO {note}")
	if args.label:
		print(f"INFO labels: {', '.join(sorted(set(args.label)))}")
	return 1 if failed else 0


if __name__ == "__main__":
	sys.exit(main())
