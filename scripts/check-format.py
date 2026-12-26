#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Haiku formatting on the C and C++ lines a pull request changes.

  check-format.py BASE [--apps] [--binary haiku-format] [--github]

Runs Haiku's own formatter, haiku-format (a clang-format with the Haiku
style, https://github.com/owenca/haiku-format), through git clang-format on
the lines changed since the merge base of BASE and the working tree, the way
Haiku's Gerrit bot does. Only R5's and Haiku's C and C++ under distro/ are
looked at, the files the haiku-style check of check-pr-policy.py looks at;
someone else's code keeps its style.

Every place where haiku-format would write the code differently is printed
with the suggested text, as a GitHub warning with --github. The script always
exits 0: the suggestions are advice (docs/REVIEW-RULES.md, R11), and a
problem with the formatter or git is printed as a warning, not a failure.

With --apps the current folder is a checkout of r5-apps, and all its C and C++
is looked at.

The working tree must be the pull request's head.
"""
from __future__ import annotations

import argparse
import importlib.util
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("check_pr_policy",
	ROOT / "scripts" / "check-pr-policy.py")
policy = importlib.util.module_from_spec(SPEC)
# Registered first: its dataclasses look their module up by name.
sys.modules[SPEC.name] = policy
SPEC.loader.exec_module(policy)

HUNK_RE = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")


def escape_data(text: str) -> str:
	"""A GitHub workflow command's message."""
	return text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")


def escape_property(text: str) -> str:
	"""A GitHub workflow command's property value, such as file=."""
	return escape_data(text).replace(":", "%3A").replace(",", "%2C")


def git(*args: str) -> str:
	return subprocess.run(["git", *args], cwd=ROOT, check=True,
		capture_output=True, text=True).stdout


def checked_files(merge_base: str) -> list[str]:
	"""Changed R5 and Haiku C/C++ files under distro/, as haiku-style picks
	them."""
	names = git("diff", "--name-only", "--diff-filter=AMR", merge_base,
		"--", policy.code_root or ".").splitlines()
	files = []
	for name in names:
		path = ROOT / name
		if not path.is_file():
			continue
		lines = path.read_text(errors="replace").split("\n")
		if policy.style_checked(name, lines, False):
			files.append(name)
	return files


def suggestions(diff: str) -> list[tuple[str, int, int, str, str]]:
	"""(file, line, count, current text, suggested text) per run of changed
	lines in a unified diff (git clang-format --diff, with context).

	A hunk is read by the line counts in its header, so a removed line that
	starts with "-- " or an added line that starts with "++ " is a line of
	the hunk, not a file header. line and count are on the current side; a
	pure insertion has count 0 and goes before line."""
	found = []
	path = None
	lines = diff.split("\n")
	i = 0
	while i < len(lines):
		line = lines[i]
		i += 1
		if line.startswith("+++ "):
			name = line[4:].split("\t")[0]
			path = name[2:] if name.startswith("b/") else None
			continue
		match = HUNK_RE.match(line)
		if match is None or path is None:
			continue
		old_line = int(match.group(1))
		old_left = int(match.group(2) or "1")
		new_left = int(match.group(4) or "1")
		if old_left == 0:
			# "@@ -N,0" inserts after line N.
			old_line += 1
		block = None
		while (old_left > 0 or new_left > 0) and i < len(lines):
			line = lines[i]
			i += 1
			if line.startswith("\\"):
				# "\ No newline at end of file"
				continue
			kind, text = line[:1], line[1:]
			if kind == "-" and old_left > 0:
				if block is None:
					block = [old_line, [], []]
				block[1].append(text)
				old_line += 1
				old_left -= 1
			elif kind == "+" and new_left > 0:
				if block is None:
					block = [old_line, [], []]
				block[2].append(text)
				new_left -= 1
			else:
				# Context: " ", or "" for an empty context line.
				if block is not None:
					found.append((path, block[0], len(block[1]),
						"\n".join(block[1]), "\n".join(block[2])))
					block = None
				old_line += 1
				old_left -= 1
				new_left -= 1
		if block is not None:
			found.append((path, block[0], len(block[1]),
				"\n".join(block[1]), "\n".join(block[2])))
	return found


def warn(message: str, github: bool) -> int:
	print(f"warning: {message}")
	if github:
		print(f"::warning title=format::{escape_data(message)}")
	return 0


def main() -> int:
	global ROOT
	parser = argparse.ArgumentParser(description=__doc__,
		formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("base")
	parser.add_argument("--binary", default="haiku-format")
	parser.add_argument("--apps", action="store_true")
	parser.add_argument("--github", action="store_true")
	args = parser.parse_args()
	if args.apps:
		ROOT = pathlib.Path.cwd()
		policy.code_root = ""

	if shutil.which(args.binary) is None and not os.path.isfile(args.binary):
		return warn(f"{args.binary} not found, the format check did not run "
			"(docs/REVIEW-RULES.md, R11, says how to build it)", args.github)
	if shutil.which("git-clang-format") is None:
		return warn("git-clang-format not found, the format check did not run",
			args.github)

	try:
		merge_base = git("merge-base", args.base, "HEAD").strip()
		files = checked_files(merge_base)
	except subprocess.CalledProcessError as error:
		return warn("git failed, the format check did not run: "
			f"{' '.join(error.cmd)}: {(error.stderr or '').strip()[:200]}",
			args.github)
	if not files:
		print("format: no R5 or Haiku C/C++ file changed")
		return 0
	process = subprocess.run(["git", "clang-format", "--binary", args.binary,
		"--diff", "--style", "Haiku", "--extensions",
		"c,cc,cpp,cxx,h,hh,hpp,hxx", merge_base, "--", *files], cwd=ROOT,
		capture_output=True, text=True)
	if process.returncode not in (0, 1) or "error:" in process.stderr:
		return warn("git clang-format failed, the format check did not run: "
			+ process.stderr.strip()[:300], args.github)
	found = suggestions(process.stdout)
	for path, line, count, current, suggested in found:
		where = f"{path}:{line}" + (f"-{line + count - 1}" if count > 1 else "")
		print(f"WARN format {where}: haiku-format writes it as:")
		for text in (suggested or "(nothing)").split("\n"):
			print(f"    {text}")
		if args.github:
			message = "R11: haiku-format writes it as:\n" + (suggested or
				"(these lines removed)")
			print(f"::warning file={escape_property(path)},line={line},"
				f"title=format::{escape_data(message)}")
	print(f"format: {len(files)} files checked, {len(found)} suggestions "
		"(warnings only; apply them with "
		f"git clang-format --binary {args.binary} {args.base})")
	return 0


if __name__ == "__main__":
	sys.exit(main())
