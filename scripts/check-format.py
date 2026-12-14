#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Haiku formatting on the C and C++ lines a pull request changes.

  check-format.py BASE [--binary haiku-format]

Runs Haiku's own formatter, haiku-format (a clang-format with the Haiku
style, https://github.com/owenca/haiku-format), through git clang-format on
the lines changed since the merge base of BASE and the working tree, the way
Haiku's Gerrit bot does. Only R5's and Haiku's C and C++ under distro/ are
looked at, the files the haiku-style check of check-pr-policy.py looks at;
someone else's code keeps its style.

Every place where haiku-format would write the code differently is printed
with the suggested text, as a GitHub warning with --github. It never fails:
the suggestions are advice (docs/REVIEW-RULES.md, R11). Exit status 2 only
when the formatter cannot be run.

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


def git(*args: str) -> str:
	return subprocess.run(["git", *args], cwd=ROOT, check=True,
		capture_output=True, text=True).stdout


def checked_files(merge_base: str) -> list[str]:
	"""Changed R5 and Haiku C/C++ files under distro/, as haiku-style picks
	them."""
	names = git("diff", "--name-only", "--diff-filter=AMR", merge_base,
		"--", "distro").splitlines()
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
	"""(file, line, count, current text, suggested text) per hunk."""
	found = []
	path = None
	hunk = None
	for line in diff.splitlines() + ["@@ end"]:
		if line.startswith("+++ "):
			name = line[4:]
			path = name[2:] if name.startswith("b/") else None
			continue
		if line.startswith("--- ") or line.startswith("diff --git"):
			continue
		if line.startswith("@@"):
			if hunk is not None and path is not None:
				found.append((path, hunk[0], hunk[1], "\n".join(hunk[2]),
					"\n".join(hunk[3])))
			hunk = None
			match = re.match(r"@@ -(\d+)(?:,(\d+))? \+\d+(?:,\d+)? @@", line)
			if match:
				hunk = [int(match.group(1)), int(match.group(2) or "1"), [], []]
			continue
		if hunk is None:
			continue
		if line.startswith("-"):
			hunk[2].append(line[1:])
		elif line.startswith("+"):
			hunk[3].append(line[1:])
	return found


def main() -> int:
	parser = argparse.ArgumentParser(description=__doc__,
		formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("base")
	parser.add_argument("--binary", default="haiku-format")
	parser.add_argument("--github", action="store_true")
	args = parser.parse_args()

	if shutil.which(args.binary) is None and not os.path.isfile(args.binary):
		print(f"error: {args.binary} not found (docs/REVIEW-RULES.md, R11, says how to build it)")
		return 2
	if shutil.which("git-clang-format") is None:
		print("error: git-clang-format not found (apt install clang-format)")
		return 2

	merge_base = git("merge-base", args.base, "HEAD").strip()
	files = checked_files(merge_base)
	if not files:
		print("format: no R5 or Haiku C/C++ file under distro/ changed")
		return 0
	process = subprocess.run(["git", "clang-format", "--binary", args.binary,
		"--diff", "--style", "Haiku", "--extensions", "c,cc,cpp,cxx,h,hh,hpp,hxx", merge_base,
		"--", *files], cwd=ROOT, capture_output=True, text=True)
	output = process.stdout
	if process.returncode not in (0, 1) or "error:" in process.stderr:
		print(process.stderr)
		return 2
	found = suggestions(output)
	for path, line, count, current, suggested in found:
		where = f"{path}:{line}" + (f"-{line + count - 1}" if count > 1 else "")
		print(f"WARN format {where}: haiku-format writes it as:")
		for text in (suggested or "(nothing)").split("\n"):
			print(f"    {text}")
		if args.github:
			message = "R11: haiku-format writes it as:\n" + (suggested or
				"(these lines removed)")
			message = message.replace("%", "%25").replace("\r", "%0D") \
				.replace("\n", "%0A")
			where = path.replace("%", "%25").replace(":", "%3A") \
				.replace(",", "%2C")
			print(f"::warning file={where},line={line},title=format::{message}")
	print(f"format: {len(files)} files checked, {len(found)} suggestions "
		"(warnings only; apply them with "
		f"git clang-format --binary {args.binary} {args.base})")
	return 0


if __name__ == "__main__":
	sys.exit(main())
