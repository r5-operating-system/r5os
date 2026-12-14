#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Tests for the spdx-snippet and snippet-placement checks of
scripts/check-pr-policy.py.

Run: python3 scripts/test-check-pr-policy.py

Each test builds a small git repository in a temporary directory: a Haiku
file under haiku/, its copy under distro/ with an R5 snippet, and one
change on top. Only the findings of the check under test are looked at
(the other checks need files of the real tree, such as the pebble source).
"""

import importlib.util
import os
import subprocess
import tempfile
import unittest


HERE = os.path.dirname(os.path.abspath(__file__))
SPEC = importlib.util.spec_from_file_location(
	"check_pr_policy", os.path.join(HERE, "check-pr-policy.py"))
policy = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(policy)


HAIKU_PATH = "haiku/src/kits/demo/Demo.cpp"
DISTRO_PATH = "distro/demo/src/kits/demo/Demo.cpp"

HEADER = [
	"/*",
	# Split so that this file's own header check does not read it as a notice.
	" * Copy" "right 2020, Haiku, Inc. All rights reserved.",
	" * Distributed under the terms of the MIT License.",
	" */",
	"",
]
BODY = [f"int haiku_value_{n} = {n};" for n in range(1, 21)]
BEGIN = [
	"// SPDX-SnippetBegin",
	"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors",
	"// SPDX-License-Identifier: MIT",
]
END = ["// SPDX-SnippetEnd"]
R5_LINE = "int r5_value = 42;"


def git(cwd, *args):
	subprocess.run(["git", *args], cwd=cwd, check=True,
		stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def write(root, path, lines):
	full = os.path.join(root, path)
	os.makedirs(os.path.dirname(full), exist_ok=True)
	with open(full, "w", encoding="utf-8", newline="\n") as file:
		file.write("\n".join(lines) + "\n")


def commit(root, message):
	git(root, "add", "-A")
	git(root, "-c", "user.name=test", "-c", "user.email=test@example.com",
		"commit", "-q", "-m", message)


class SnippetCheck(unittest.TestCase):
	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		self.root = self.tmp.name
		git(self.root, "init", "-q")
		write(self.root, HAIKU_PATH, HEADER + BODY)
		# The copy: Haiku's line 10 sits inside the R5 snippet, before the
		# R5 line.
		write(self.root, DISTRO_PATH,
			HEADER + BODY[:9] + BEGIN + [BODY[9], R5_LINE] + END + BODY[10:])
		commit(self.root, "base")

	def tearDown(self):
		self.tmp.cleanup()

	def snippet_failures(self, labels=()):
		old = os.getcwd()
		os.chdir(self.root)
		try:
			report = policy.check("HEAD~1", "HEAD", set(labels))
		finally:
			os.chdir(old)
		return [finding for finding in report.findings
			if finding.check == "spdx-snippet" and finding.level == "FAIL"]

	def test_haiku_line_moved_out_of_snippet_passes(self):
		write(self.root, DISTRO_PATH,
			HEADER + BODY[:10] + BEGIN + [R5_LINE] + END + BODY[10:])
		commit(self.root, "move Haiku's line out of the snippet")
		self.assertEqual(self.snippet_failures(), [])

	def test_changed_line_outside_snippet_fails(self):
		changed = list(BODY)
		changed[14] = "int haiku_value_15 = 1500;"
		write(self.root, DISTRO_PATH,
			HEADER + changed[:9] + BEGIN + [changed[9], R5_LINE] + END
			+ changed[10:])
		commit(self.root, "change a line outside the snippet")
		failures = self.snippet_failures()
		self.assertEqual(len(failures), 1)
		self.assertEqual(failures[0].path, DISTRO_PATH)

	def test_line_differing_only_in_spaces_still_fails(self):
		# No fuzzy match: a Haiku line with one space changed is not Haiku's.
		write(self.root, DISTRO_PATH,
			HEADER + BODY[:9] + ["int haiku_value_10  = 10;"] + BEGIN
			+ [R5_LINE] + END + BODY[10:])
		commit(self.root, "move a changed line out of the snippet")
		self.assertEqual(len(self.snippet_failures()), 1)

	def upstream_update(self, extra=()):
		# Haiku rewrites most of the file; the pull request brings the new
		# Haiku into haiku/ and into the copy, keeping the R5 snippet.
		new = [f"int haiku_new_{n} = {n};" for n in range(1, 21)]
		write(self.root, HAIKU_PATH, HEADER + new)
		write(self.root, DISTRO_PATH,
			HEADER + new[:9] + BEGIN + [R5_LINE] + END + list(extra)
			+ new[9:])
		commit(self.root, "Haiku update")

	def test_upstream_merge_passes_new_haiku_lines(self):
		self.upstream_update()
		self.assertEqual(self.snippet_failures({"upstream-merge"}), [])

	def test_new_haiku_lines_fail_without_the_label(self):
		self.upstream_update()
		self.assertTrue(self.snippet_failures())

	def test_upstream_merge_still_fails_an_r5_line(self):
		self.upstream_update(["int r5_outside = 7;"])
		self.assertEqual(len(self.snippet_failures({"upstream-merge"})), 1)

R5_FILE = "distro/demo/src/apps/demo/Demo.cpp"
R5_HEADER = [
	"/*",
	" * Copy" "right 2020, Haiku, Inc. All rights reserved.",
	" * Distributed under the terms of the MIT License.",
	" */",
	"",
	"void",
	"Demo()",
	"{",
]
R5_FOOTER = ["}"]


def placement(lines):
	return [number for number, _ in policy.snippet_placement(lines)]


class SnippetPlacement(unittest.TestCase):
	"""Where an SPDX-SnippetBegin or SPDX-SnippetEnd line may sit."""

	def test_between_statements_passes(self):
		self.assertEqual(placement(R5_HEADER + ["\tfoo();"] + BEGIN
			+ ["\tbar(1,", "\t\t2);"] + END + ["\tbaz();"] + R5_FOOTER), [])

	def test_inside_argument_list_fails(self):
		lines = R5_HEADER + ["\tfoo(1,"] + BEGIN + ["\t\t2,"] + END \
			+ ["\t\t3);"] + R5_FOOTER
		self.assertEqual(placement(lines),
			[len(R5_HEADER) + 2, len(R5_HEADER) + 6])

	def test_unbalanced_parenthesis_fails(self):
		lines = R5_HEADER + BEGIN + ["\tfoo(\"%d\","] + END \
			+ ["\t\tvalue);"] + R5_FOOTER
		self.assertIn(len(R5_HEADER) + 1, placement(lines))

	def test_operator_continues_fails(self):
		lines = R5_HEADER + ["\tif (a"] + BEGIN + ["\t\t|| b"] + END \
			+ ["\t\t|| c)", "\t\treturn;"] + R5_FOOTER
		self.assertEqual(len(placement(lines)), 2)

	def test_if_split_from_its_body_fails(self):
		lines = R5_HEADER + BEGIN + ["\tif (r5)"] + END + ["\t\treturn;"] \
			+ R5_FOOTER
		self.assertEqual(placement(lines), [len(R5_HEADER) + 5])

	def test_between_initializer_items_fails(self):
		lines = ["Demo::Demo()", "\t:", "\tfA(0),"] + BEGIN + ["\tfB(1),"] \
			+ END + ["\tfC(2)", "{", "}"]
		self.assertEqual(placement(lines), [4, 8])

	def test_whole_initializer_list_passes(self):
		lines = ["Demo::Demo()", "\t:"] + BEGIN + ["\tfA(0),", "\tfB(1)"] \
			+ END + ["{", "}"]
		self.assertEqual(placement(lines), [])

	def test_whole_if_block_and_function_pass(self):
		lines = BEGIN + ["#if R5", "static int sValue = 1;", "#endif"] + END \
			+ [""] + BEGIN + ["void", "R5Demo()", "{", "\tfoo(1,", "\t\t2);",
			"}"] + END
		self.assertEqual(placement(lines), [])

	def test_label_and_case_pass(self):
		lines = R5_HEADER + ["\tswitch (what) {", "\t\tcase 1:"] + BEGIN \
			+ ["\t\t\tfoo();"] + END + ["\t\t\tbreak;", "\t}", "public:"] \
			+ BEGIN + ["\tint fValue;"] + END + R5_FOOTER
		self.assertEqual(placement(lines), [])

	def test_comment_and_string_are_not_code(self):
		lines = R5_HEADER + ["\tfoo(); // a, b,", "\tputs(\"(\");"] + BEGIN \
			+ ["\tbar();"] + END + ["\t/* ) */ baz();"] + R5_FOOTER
		self.assertEqual(placement(lines), [])


class SnippetPlacementCheck(unittest.TestCase):
	"""The check sees only the markers that a pull request adds or moves."""

	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		self.root = self.tmp.name
		git(self.root, "init", "-q")
		# An old marker inside an argument list, already on the base.
		self.base = R5_HEADER + ["\tfoo(1,"] + BEGIN + ["\t\t2,"] + END \
			+ ["\t\t3);", "\tbar();", "\tbaz();"] + R5_FOOTER
		write(self.root, R5_FILE, self.base)
		commit(self.root, "base")

	def tearDown(self):
		self.tmp.cleanup()

	def failures(self):
		old = os.getcwd()
		os.chdir(self.root)
		try:
			report = policy.check("HEAD~1", "HEAD", set())
		finally:
			os.chdir(old)
		return [finding for finding in report.findings
			if finding.check == "snippet-placement" and finding.level == "FAIL"]

	def test_old_marker_does_not_block(self):
		lines = list(self.base)
		lines[lines.index("\tbaz();")] = "\tbaz(4);"
		write(self.root, R5_FILE, lines)
		commit(self.root, "change another line")
		self.assertEqual(self.failures(), [])

	def test_new_marker_in_argument_list_fails(self):
		lines = list(self.base)
		at = lines.index("\tbar();")
		lines[at:at + 1] = ["\tbar(1,"] + BEGIN + ["\t\t2,"] + END \
			+ ["\t\t3);"]
		write(self.root, R5_FILE, lines)
		commit(self.root, "a marker inside an argument list")
		failures = self.failures()
		self.assertEqual([f.line for f in failures], [at + 2, at + 6])
		self.assertTrue(all(f.path == R5_FILE for f in failures))
		self.assertIn("must wrap whole statements", failures[0].message)

	def test_new_marker_between_statements_passes(self):
		lines = list(self.base)
		at = lines.index("\tbar();")
		lines[at:at + 1] = BEGIN + ["\tbar();"] + END
		write(self.root, R5_FILE, lines)
		commit(self.root, "a marker between statements")
		self.assertEqual(self.failures(), [])

	def test_moved_marker_fails(self):
		# The old End moves one line up, still inside the argument list;
		# git may show it as the code line moving down past the marker.
		lines = list(self.base)
		end = lines.index(END[0])
		lines[end - 1], lines[end] = lines[end], lines[end - 1]
		write(self.root, R5_FILE, lines)
		commit(self.root, "move a marker")
		self.assertEqual([f.line for f in self.failures()],
			[len(R5_HEADER) + 2, end])

	def test_other_file_types_are_skipped(self):
		write(self.root, "distro/demo/demo.py", ["foo(1,"] + ["# " + BEGIN[0][3:]]
			+ ["    2)"])
		commit(self.root, "a Python file")
		self.assertEqual(self.failures(), [])


if __name__ == "__main__":
	unittest.main()
