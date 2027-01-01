#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Tests for the spdx-snippet, snippet-placement, haiku-style, indent-tabs,
product-name, layer-inside, ported-from-pair, subject-length and
tested-section checks of
scripts/check-pr-policy.py, and of the review rules (docs/REVIEW-RULES.md).

Run: python3 scripts/test-check-pr-policy.py

Each test builds a small git repository in a temporary directory: a Haiku
file under haiku/, its copy under distro/ with an R5 snippet, and one
change on top. Only the findings of the check under test are looked at
(the other checks need files of the real tree, such as the pebble source).
"""

import importlib.util
import os
import subprocess
import sys
import tempfile
import time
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

	def two_line_update(self, line):
		# The copy has little in common with Haiku's file, so only the lines
		# themselves can show that they are Haiku's.
		own = [f"int r5_only_{n} = {n};" for n in range(1, 81)]
		write(self.root, DISTRO_PATH, HEADER + BEGIN + own + END + BODY[:3])
		commit(self.root, "a copy that is mostly R5's")
		write(self.root, HAIKU_PATH, HEADER + BODY + ["int haiku_new = 1;"])
		write(self.root, DISTRO_PATH,
			HEADER + BEGIN + own + END + BODY[:3] + [line])
		commit(self.root, "Haiku update")

	def test_upstream_merge_passes_a_line_it_adds_to_haiku(self):
		self.two_line_update("int haiku_new = 1;")
		self.assertEqual(self.snippet_failures({"upstream-merge"}), [])

	def test_a_line_it_adds_to_haiku_fails_without_the_label(self):
		self.two_line_update("int haiku_new = 1;")
		self.assertEqual(len(self.snippet_failures()), 1)

	def test_upstream_merge_fails_a_line_not_added_to_haiku(self):
		self.two_line_update("int haiku_new = 2;")
		self.assertEqual(len(self.snippet_failures({"upstream-merge"})), 1)

	def subject_failures(self, labels=()):
		old = os.getcwd()
		os.chdir(self.root)
		try:
			report = policy.check("base", "HEAD", set(labels))
		finally:
			os.chdir(old)
		return [finding for finding in report.findings
			if finding.check == "subject-length" and finding.level == "FAIL"]

	def haiku_commit_merged(self):
		# Haiku's history has its files at the top and no distro/.
		git(self.root, "branch", "-M", "trunk")
		git(self.root, "branch", "base")
		git(self.root, "checkout", "-q", "--orphan", "upstream")
		git(self.root, "rm", "-rfq", ".")
		write(self.root, "src/File.cpp", BODY)
		commit(self.root, "kernel: " + "a long subject " * 6)
		git(self.root, "checkout", "-q", "trunk")
		git(self.root, "-c", "user.name=test", "-c",
			"user.email=test@example.com", "merge", "-q", "-s", "ours",
			"--allow-unrelated-histories", "-m", "Merge Haiku", "upstream")

	def test_upstream_merge_passes_a_long_subject_of_haiku(self):
		self.haiku_commit_merged()
		self.assertEqual(self.subject_failures({"upstream-merge"}), [])
		self.assertEqual(len(self.subject_failures()), 1)

	def test_upstream_merge_fails_a_long_subject_of_r5(self):
		git(self.root, "branch", "base")
		write(self.root, "distro/new.txt", ["text"])
		commit(self.root, "Kernel - " + "a long subject " * 6)
		self.assertEqual(len(self.subject_failures({"upstream-merge"})), 1)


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

	def test_starts_with_closing_brace_fails(self):
		# Starts with the previous function's "}", ends before the new one's.
		lines = ["void", "a()", "{", "\tfoo();"] + BEGIN + ["}", "", "",
			"void", "b()", "{", "\tbar();"] + END + ["}"]
		self.assertEqual(placement(lines), [5, 15])

	def test_only_a_closing_brace_fails(self):
		lines = ["void", "a()", "{", "\tif (x) {", "\t\tfoo();"] + BEGIN \
			+ ["\t}"] + END + ["}"]
		self.assertEqual(len(placement(lines)), 2)

	def test_ends_inside_an_open_block_fails(self):
		lines = R5_HEADER + BEGIN + ["\tfor (int i = 0; i < 4; i++) {",
			"\t\tfoo(i);"] + END + ["\t}"] + R5_FOOTER
		self.assertEqual(len(placement(lines)), 2)

	def test_starts_inside_a_loop_body_fails(self):
		lines = R5_HEADER + ["\twhile (x) {"] + BEGIN + ["\t\tfoo();", "\t}"] \
			+ END + R5_FOOTER
		self.assertEqual(len(placement(lines)), 2)

	def test_crossing_else_fails(self):
		lines = R5_HEADER + ["#ifdef R5"] + BEGIN + ["\tfoo();", "#else",
			"\tbar();"] + END + ["#endif"] + R5_FOOTER
		self.assertEqual(len(placement(lines)), 2)
		lines = R5_HEADER + BEGIN + ["#ifdef R5", "\tfoo();"] + END \
			+ ["#endif"] + R5_FOOTER
		self.assertEqual(len(placement(lines)), 2)

	def test_whole_blocks_pass(self):
		lines = R5_HEADER + BEGIN + ["\tif (x) {", "\t\tfoo();", "\t}",
			"#ifdef R5", "\tif (a) {", "#else", "\tif (b) {", "#endif",
			"\t\tbar();", "\t}"] + END + R5_FOOTER
		self.assertEqual(placement(lines), [])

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


STYLE_FILE = "distro/demo/src/apps/demo/Style.cpp"
STYLE_BASE = [
	"/*",
	" * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors",
	" * SPDX-License-Identifier: MIT",
	" */",
	"",
	"",
	"void",
	"Style()",
	"{",
	"    if(old)",
	"\t\treturn;",
	"}",
]


class RepoTest(unittest.TestCase):
	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		self.root = self.tmp.name
		git(self.root, "init", "-q")
		write(self.root, STYLE_FILE, STYLE_BASE)
		commit(self.root, "base")

	def tearDown(self):
		self.tmp.cleanup()

	def findings(self, check, labels=(), body=None, base="HEAD~1"):
		old = os.getcwd()
		os.chdir(self.root)
		try:
			report = policy.check(base, "HEAD", set(labels), body)
		finally:
			os.chdir(old)
		self.report = report
		return [finding for finding in report.findings
			if finding.check == check and finding.level == "FAIL"]


class StyleChecks(RepoTest):
	def add_lines(self, extra, path=STYLE_FILE, base=STYLE_BASE):
		lines = list(base)
		lines[-1:-1] = extra
		write(self.root, path, lines)
		commit(self.root, "add lines")
		return len(base)

	def test_haiku_style_on_an_added_line(self):
		at = self.add_lines(["\tif(r5)", "\t\treturn;"])
		failures = self.findings("haiku-style")
		self.assertEqual([f.line for f in failures], [at])
		self.assertIn("Missing space after control statement",
			failures[0].message)

	def test_old_lines_are_not_checked(self):
		self.add_lines(["\tif (r5)", "\t\treturn;"])
		self.assertEqual(self.findings("haiku-style"), [])
		self.assertEqual(self.findings("indent-tabs"), [])

	def test_space_indent_fails(self):
		at = self.add_lines(["\tif (r5)", "    \treturn;", "  \tfoo();"])
		failures = self.findings("indent-tabs")
		self.assertEqual([f.line for f in failures], [at + 1])
		self.assertIn("lines", failures[0].message)

	def test_third_party_and_labels_are_skipped(self):
		path = "distro/demo/third_party/demo.c"
		write(self.root, path, ["/* Upstream code. */", "int f(void)", "{",
			"    return 0;", "}"])
		commit(self.root, "third-party file")
		self.assertEqual(self.findings("indent-tabs"), [])
		self.add_lines(["    if(r5) return;"])
		self.assertEqual(self.findings("indent-tabs", {"third-party-import"}),
			[])
		self.assertEqual(self.findings("haiku-style", {"upstream-merge"}), [])

	def test_other_owner_keeps_its_style(self):
		path = "distro/demo/bsd.c"
		write(self.root, path, ["/*", " * Copy" "right (c) 2006 Someone Else",
			" * Permission to use, copy, modify ... ISC", " */",
			"int f(void)", "{", "    return 0;", "}"])
		commit(self.root, "a BSD file")
		self.assertEqual(self.findings("indent-tabs"), [])

	def test_haiku_file_is_checked(self):
		path = "distro/demo/haiku.cpp"
		write(self.root, path, HEADER + ["int f()", "{", "    return 0;", "}"])
		commit(self.root, "a Haiku file")
		self.assertEqual([f.line for f in self.findings("indent-tabs")],
			[len(HEADER) + 3])

	def test_comments_strings_and_haiku_false_alarms_pass(self):
		text = "\n".join([
			"/*",
			" * SPDX-License-Identifier: MIT",
			" */",
			"#include <sys/types.h>",
			"",
			"",
			"struct Pair {",
			"\tint\ta;",
			"};",
			"",
			"",
			"BView*",
			"Make()",
			"{",
			"\tputs(\"a,b if(x)\"); // x=y,z",
			"\treturn NULL;",
			"}",
			"// SPDX-SnippetEnd",
			"",
			"",
		]) + "\n"
		added = set(range(1, text.count("\n") + 1))
		self.assertEqual(policy.haiku_style_findings(text, added), [])

	def test_haiku_rules_still_fire_in_code(self):
		text = "void\nf()\n{\n\tif(x)\n\t\ty=1;\n\tz = a +\n\t\tb;\n}\n"
		names = {message.split(":")[0] for _, message
			in policy.haiku_style_findings(text, {4, 5, 6})}
		self.assertEqual(names, {"Missing space after control statement",
			"Missing space after operator", "Operator at line end"})

	def test_calls_typedefs_and_extern_blocks_pass(self):
		text = "\n".join([
			"extern \"C\" {",
			"typedef struct {",
			"\tint\ta;",
			"} pair_t;",
			"void",
			"f()",
			"{",
			"\tintel_gpu_switch(1);",
			"}",
			"",
			"",
			"}",
			"#endif",
		]) + "\n"
		added = set(range(1, text.count("\n") + 1))
		self.assertEqual(policy.haiku_style_findings(text, added), [])

	def test_function_end_and_switch_still_fire(self):
		text = "void\nf()\n{\n\tswitch(x) {}\n}\nvoid\ng()\n{\n}\n"
		names = sorted(message.split(":")[0] for _, message
			in policy.haiku_style_findings(text, set(range(1, 10))))
		self.assertEqual(names, ["Lines between functions < 2",
			"Missing space after control statement"])

	def crlf_findings(self, base_ending):
		git(self.root, "config", "core.autocrlf", "false")
		path = "distro/demo/crlf.cpp"
		base = [line + base_ending for line in STYLE_BASE]
		write(self.root, path, base)
		commit(self.root, "base file")
		write(self.root, path, base[:-1] + ["int\tgNew = 0;\r"] + base[-1:])
		commit(self.root, "add a line")
		return [f for f in self.findings("haiku-style")
			if f.path == path and "Windows Line Ending" in f.message]

	def test_crlf_in_a_crlf_file_passes(self):
		self.assertEqual(self.crlf_findings("\r"), [])

	def test_crlf_in_an_lf_file_fails(self):
		self.assertEqual(len(self.crlf_findings("")), 1)

	def test_catkeys_text_may_end_in_a_space(self):
		lines = ["1\tenglish\tx-vnd.R5-Demo\t1",
			"Error: \tDemo\t\tError: "]
		write(self.root, "distro/catalogs/apps/demo/en.catkeys", lines)
		commit(self.root, "Demo - a catalog")
		self.assertEqual(self.findings("line-endings"), [])

	def test_space_at_the_end_still_fails_elsewhere(self):
		write(self.root, "distro/catalogs/apps/demo/README.md", ["Error: "])
		commit(self.root, "Demo - a text")
		self.assertEqual(len(self.findings("line-endings")), 1)

	def test_catkeys_rewritten_as_crlf_fails(self):
		git(self.root, "config", "core.autocrlf", "false")
		path = "distro/catalogs/apps/demo/en.catkeys"
		lines = [f"Text {n}\tDemo\t\tText {n}" for n in range(40)]
		write(self.root, path, lines)
		commit(self.root, "Demo - a catalog")
		write(self.root, path,
			[line + "\r" for line in lines + ["New\tDemo\t\tNew"]])
		commit(self.root, "Demo - one more text")
		self.assertEqual(len(self.findings("line-endings")), 1)

	def test_space_indented(self):
		self.assertTrue(policy.space_indented("    foo();"))
		self.assertTrue(policy.space_indented("\t  foo();"))
		self.assertFalse(policy.space_indented("\tfoo();"))
		self.assertFalse(policy.space_indented("\t * comment"))
		self.assertFalse(policy.space_indented(" */"))
		self.assertFalse(policy.space_indented("   "))


class ProductName(RepoTest):
	"""Text a person sees says R5, not Haiku or BeOS."""

	def names(self, lines, path="distro/demo/Demo.cpp", allowed=(), added=None):
		text = "\n".join(lines) + "\n"
		if added is None:
			added = set(range(1, len(lines) + 1))
		return [number for number, _ in policy.product_name_findings(path, text,
			added, list(allowed))]

	def test_visible_text_fails(self):
		self.assertEqual(self.names([
			'\tlabel->SetText(B_TRANSLATE("Welcome to Haiku"));',
			'\talert = new BAlert("", "Made for BeOS.", "OK");',
			'\tprintf("Haiku\'s disks\\n");',
		]), [1, 2, 3])

	def test_second_line_of_a_string_fails(self):
		self.assertEqual(self.names(['\tSetText("Restart the computer. "',
			'\t\t"Haiku starts again.");']), [2])

	def test_rdef_fails(self):
		self.assertEqual(self.names(['\tshort_info = "Haiku Mail",'],
			"distro/demo/Demo.rdef"), [1])

	def test_code_and_other_names_pass(self):
		self.assertEqual(self.names([
			"// Haiku does this with \"Haiku\" too.",
			'/* "Haiku" */',
			'#include "Haiku.h"',
			'const char* kSignature = "application/x-vnd.Haiku-Mail";',
			'SetText("HaikuDepot and HaikuPorts");',
			'const char* kSite = "https://www.haiku-os.org/";',
			'\tdprintf("Haiku revision: %s\\n",',
			'\t\tname, "Haiku");',
			'\tif (strcmp(name, "Haiku") == 0)',
			'\t\treturn;',
		]), [])

	def test_copyright_passes_but_not_the_name_before_it(self):
		self.assertEqual(self.names([
			'\tlong_info = "Mail, \u00a92005-2026 Haiku, Inc."',
			'\tlong_info = "Mail. Copyright 2009 Haiku"',
			'\tlong_info = "Haiku Mail, \u00a92005-2026 Haiku, Inc."',
		], "distro/demo/Demo.rdef"), [3])

	def test_old_lines_pass(self):
		self.assertEqual(self.names(['SetText("Haiku");', 'SetText("Haiku");'],
			added={2}), [2])

	def test_translation_only_when_the_english_does_not(self):
		self.assertEqual(self.names([
			'msgid "Quit R5"', 'msgstr "Haiku beenden"', "",
			'msgid "Classic (Haiku)"', 'msgstr "Klassisch (Haiku)"', "",
			'msgid ""', '"Restart "', '"R5"', 'msgstr ""', '"Haiku "',
			'"neu starten"',
		], "distro/catalogs/demo/de.po"), [2, 11])

	def test_allow_list(self):
		allowed = [("distro/demo/*", "from Haiku's Pairs")]
		line = 'SetText("Part of R5, from Haiku\'s Pairs.");'
		self.assertEqual(self.names([line], allowed=allowed), [])
		self.assertEqual(self.names([line], "distro/other/Demo.cpp", allowed),
			[1])
		self.assertEqual(self.names(['SetText("Haiku, from Haiku\'s Pairs");'],
			allowed=allowed), [1])
		with self.assertRaises(ValueError):
			policy.product_allow_list("distro/demo/*\tHaiku\n")

	def test_the_tree_s_allow_list_reads(self):
		with open(os.path.join(HERE, "check-product-name-allow.tsv"),
				encoding="utf-8") as file:
			self.assertTrue(policy.product_allow_list(file.read()))

	def test_whole_check(self):
		write(self.root, "distro/demo/New.cpp", ['SetText("Haiku");'])
		write(self.root, "docs/New.cpp", ['SetText("Haiku");'])
		write(self.root, "distro/demo/tests/New.cpp", ['SetText("Haiku");'])
		commit(self.root, "add")
		found = self.findings("product-name")
		self.assertEqual([(f.path, f.line, f.level) for f in found],
			[("distro/demo/New.cpp", 1, "FAIL")])
		self.assertEqual(self.findings("product-name",
			{policy.LABEL_THIRD_PARTY}), [])


class CommitChecks(RepoTest):
	def commit_message(self, message):
		write(self.root, f"distro/demo/notes-{abs(hash(message))}.txt",
			[message[:20]])
		git(self.root, "add", "-A")
		git(self.root, "-c", "user.name=test", "-c", "user.email=t@example.com",
			"commit", "-q", "-m", message)

	def test_long_subject_fails(self):
		self.commit_message("Area - " + "x" * 70)
		self.assertEqual(len(self.findings("subject-length")), 1)

	def test_short_subject_passes(self):
		self.commit_message("Area - " + "x" * 65)
		self.assertEqual(self.findings("subject-length"), [])

	def test_merge_commit_is_exempt(self):
		git(self.root, "branch", "side")
		self.commit_message("main side")
		git(self.root, "checkout", "-q", "side")
		self.commit_message("side change")
		git(self.root, "checkout", "-q", "trunk")
		git(self.root, "-c", "user.name=test", "-c", "user.email=t@example.com",
			"merge", "-q", "--no-ff", "side", "-m", "Merge " + "y" * 80)
		self.assertEqual(self.findings("subject-length", base="HEAD~2"), [])

	def test_ported_from_alone_fails(self):
		self.commit_message("Area - fix\n\nPorted-from: RenkuOS/Source abc123")
		failures = self.findings("ported-from-pair")
		self.assertEqual(len(failures), 1)
		self.assertIn("without Ported-from-license:", failures[0].message)

	def test_license_alone_fails(self):
		self.commit_message("Area - fix\n\nPorted-from-license: MIT")
		self.assertEqual(len(self.findings("ported-from-pair")), 1)

	def test_both_trailers_pass(self):
		self.commit_message("Area - fix\n\nPorted-from: RenkuOS/Source abc123\n"
			"Ported-from-license: MIT")
		self.assertEqual(self.findings("ported-from-pair"), [])


class TestedSection(RepoTest):
	def setUp(self):
		super().setUp()
		write(self.root, "distro/demo/notes.txt", ["note"])
		commit(self.root, "a note")

	def test_no_body_is_skipped(self):
		self.assertEqual(self.findings("tested-section"), [])
		self.assertTrue(any("tested-section" in note
			for note in self.report.notes))

	def test_missing_section_fails(self):
		self.assertEqual(len(self.findings("tested-section",
			body="Fixes a thing.\n\n**Tested**\nyes")), 1)

	def test_heading_and_bold_line_pass(self):
		for body in ("Text\n\n## How this was tested\n\nQEMU",
				"Text\r\n**How this was tested**\r\nQEMU",
				"### how this was tested:\nnothing"):
			self.assertEqual(self.findings("tested-section", body=body), [],
				body)


class ReviewRules(unittest.TestCase):
	"""The review rules on added lines, without a repository."""

	KERNEL = "distro/kernel/src/demo/Demo.cpp"

	def findings(self, path, lines):
		text = "\n".join(lines) + "\n"
		return [(check, number) for check, number, _message in
			policy.review_rule_findings(path, text, set(range(1, len(lines) + 1)))]

	def checks(self, lines, check, path=KERNEL):
		return [n for c, n in self.findings(path, lines) if c == check]

	def test_each_rule_fires(self):
		found = self.findings(self.KERNEL, [
			"void",
			"Demo()",
			"{",
			"\tchar buffer[4096];",
			"\tif (fIcon != NULL)",
			"\t\tdelete fIcon;",
			"\treturn (a + b);",
			"// printf(\"x\");",
			"#if 0",
			"\tif ((status = Foo()) != B_OK)",
			"\tif (!strcmp(a, b))",
			"\tBAutolock locker(fLock);",
			"}",
		])
		self.assertEqual(found, [
			("review-kernel-stack", 4),
			("review-null-before-delete", 5),
			("review-return-parens", 7),
			("review-dead-code", 8),
			("review-dead-code", 9),
			("review-assign-in-condition", 10),
			("review-compare-result", 11),
			("review-bautolock", 12),
		])

	def test_good_code_passes(self):
		self.assertEqual(self.findings(self.KERNEL, [
			"void",
			"Demo()",
			"{",
			"\tchar name[64];",
			"\tdelete fIcon;",
			"\treturn (a + b) * c;",
			"\treturn a;",
			"\t// This explains the next line.",
			"\tif (strcmp(a, b) == 0)",
			"\tif (status != B_OK)",
			"\tAutoLocker<BLocker> locker(fLock);",
			"}",
		]), [])

	# R17

	def test_return_address_identity(self):
		path = "distro/servers/demo/Demo.cpp"
		self.assertEqual(self.checks([
			"\tteam_id team = message->ReturnAddress().Team();",
			"\tif (!message->IsSourceRemote())",
			"\tBMessenger sender = message->ReturnAddress();",
			"\tget_team_info(sender.Team(), &info);",
			"\tBMessenger other(request->ReturnAddress());",
			"\tteam_id t = other . Team();",
		], "review-return-address", path), [1, 2, 4, 6])

	def test_return_address_reply_passes(self):
		path = "distro/servers/demo/Demo.cpp"
		self.assertEqual(self.checks([
			"\tBMessenger target = message->ReturnAddress();",
			"\ttarget.SendMessage(&reply);",
			"\tteam_id team = fMessenger.Team();",
			"\t// ReturnAddress().Team() is not the sender",
			"\tsyslog(LOG_ERR, \"IsSourceRemote()\");",
			"\tbool\t\t\t\tIsSourceRemote() const;",
			"BMessage::IsSourceRemote() const",
		], "review-return-address", path), [])

	def test_stack_rule_only_in_kernel_code(self):
		self.assertEqual(self.findings("distro/apps/demo/Demo.cpp",
			["void", "f()", "{", "\tchar buffer[4096];", "}"]), [])

	# R7

	def test_stack_rule_skips_members_and_headers(self):
		struct = ["struct demo {", "\tchar name[B_PATH_NAME_LENGTH];", "};",
			"class Demo {", "private:", "\tuint8 fBuffer[4096];", "};"]
		self.assertEqual(self.checks(struct, "review-kernel-stack"), [])
		self.assertEqual(self.checks(["void", "f()", "{",
			"\tchar buffer[4096];", "}"], "review-kernel-stack",
			"distro/kernel/src/demo/Demo.h"), [])
		# fName is a member by Haiku's naming, also outside a class body.
		self.assertEqual(self.checks(["\tuint8 fBuffer[4096];"],
			"review-kernel-stack"), [])
		# A struct defined inside a function: its members are not stack.
		self.assertEqual(self.checks(["void", "f()", "{",
			"\tstruct entry {", "\t\tchar name[1024];", "\t};", "}"],
			"review-kernel-stack"), [])

	def test_stack_rule_sizes_types_and_pointers(self):
		body = ["void", "f()", "{",
			"\tchar* names[200];",
			"\tchar *paths[100];",
			"\tuint64 values[100];",
			"\tuint16 small[100];",
			"\tchar path[B_PATH_NAME_LENGTH + 1];",
			"\tuint32 grid[16][16];",
			"\tunsigned long words[64];",
			"\tchar name[B_FILE_NAME_LENGTH];",
			"}"]
		self.assertEqual(self.checks(body, "review-kernel-stack"),
			[4, 5, 6, 8, 9, 10])
		match = policy.STACK_ARRAY_RE.match("\tchar* names[200];")
		self.assertEqual(policy.array_bytes(match), 1600)
		match = policy.STACK_ARRAY_RE.match("\tuint64 values[100];")
		self.assertEqual(policy.array_bytes(match), 800)
		self.assertIsNone(policy.small_arithmetic("__import__('os')"))
		self.assertIsNone(policy.small_arithmetic("+".join(["1"] * 2000)))
		self.assertIsNone(policy.small_arithmetic("1\x00"))
		self.assertIsNone(policy.small_arithmetic("(" * 150 + "1" + ")" * 150))
		# Such a line in kernel code is not a finding and not a crash.
		self.assertEqual(self.checks(["void", "f()", "{",
			"\tuint8 b[" + "+".join(["1"] * 2000) + "];", "}"],
			"review-kernel-stack"), [])

	def test_rule_error_is_a_warning(self):
		report = policy.Report()
		original = policy.review_rule_findings
		policy.review_rule_findings = lambda *args: 1 / 0
		try:
			policy.check_review_rules(report, self.KERNEL, "x\n", {1})
		finally:
			policy.review_rule_findings = original
		self.assertEqual([(f.level, f.check) for f in report.findings],
			[("WARN", "review-rules")])
		self.assertEqual(policy.small_arithmetic("(4 * 256) + 1"), 1025)

	# R13

	def test_null_check_forms(self):
		rule = "review-null-before-delete"
		self.assertEqual(self.checks(["\tif (p != NULL) delete p;", "\tx();"],
			rule), [1])
		self.assertEqual(self.checks(["\tif (p) {", "\t\tfree(p);", "\t}",
			"\tx();"], rule), [1])
		self.assertEqual(self.checks(["\tif (p != nullptr)", "\t\tdelete[] p;"],
			rule), [1])
		self.assertEqual(self.checks(["\tif (fA->b)", "\t\tdelete fA->b;"],
			rule), [1])

	def test_null_check_with_else_passes(self):
		rule = "review-null-before-delete"
		self.assertEqual(self.checks(["\tif (p != NULL)", "\t\tdelete p;",
			"\telse", "\t\tfoo();"], rule), [])
		self.assertEqual(self.checks(["\tif (p) {", "\t\tdelete p;",
			"\t} else", "\t\tfoo();"], rule), [])
		self.assertEqual(self.checks(["\tif (p != NULL) delete p;",
			"\telse foo();"], rule), [])
		# More than the release in the block: the check is needed.
		self.assertEqual(self.checks(["\tif (p) {", "\t\tdelete p;",
			"\t\tcount--;", "\t}"], rule), [])

	# R12

	def test_assignment_in_condition(self):
		rule = "review-assign-in-condition"
		self.assertEqual(self.checks(["\tif (x = f())"], rule), [1])
		self.assertEqual(self.checks(["\tif ((x = f()) != B_OK)"], rule), [1])
		self.assertEqual(self.checks(["\tif ((a>=b) && c)"], rule), [])
		self.assertEqual(self.checks(["\tif (a->b == c)"], rule), [])
		self.assertEqual(self.checks(["\tif (a <= b)"], rule), [])
		# while conditions are left to the reviewer (docs/REVIEW-RULES.md).
		self.assertEqual(self.checks(["\twhile ((c = getc(f)) != EOF)"],
			rule), [])

	# R15

	def test_compare_result(self):
		rule = "review-compare-result"
		self.assertEqual(self.checks(["\tif (strncmp(a, b, 3)",
			"\t\t== 0)"], rule), [])
		self.assertEqual(self.checks(["\tif (a && !strcmp(a, b))"], rule), [1])
		self.assertEqual(self.checks(["\tif (a || strcmp(a, b))"], rule), [1])
		self.assertEqual(self.checks(["\tif (a != NULL",
			"\t\t&& !strcmp(a, b))"], rule), [2])
		self.assertEqual(self.checks(["\tif (strcmp(a, b) < 0 && x)"], rule),
			[])
		self.assertEqual(self.checks(["\tint result = strcmp(a, b);"], rule),
			[])

	# R3, R4

	def test_title(self):
		self.assertTrue(policy.PR_TITLE_RE.match(
			"Disks - USB sticks open without a question"))
		self.assertTrue(policy.PR_TITLE_RE.match(
			"urlwrapper - links open in the right browser"))
		self.assertTrue(policy.PR_TITLE_RE.match(
			"Disks \u2014 USB sticks open without a question"))
		self.assertFalse(policy.PR_TITLE_RE.match("fix usb sticks"))

	def generated(self, text):
		return policy.has_generated_line(text)

	def test_generated_line(self):
		self.assertTrue(self.generated(
			"text\n\U0001f916 Generated with [Claude Code](https://claude.com)"))
		self.assertTrue(self.generated("text\n\nGenerated with Claude Code\n"))
		self.assertTrue(self.generated("Generated by Claude Code"))
		self.assertTrue(self.generated("Generated  with   Claude  Code"))
		self.assertTrue(self.generated("Generated with Claude Code (Opus)"))

	def test_generated_line_quoted_passes(self):
		self.assertFalse(self.generated(
			'Only R4, the "Generated with Claude Code" line, blocks.'))
		self.assertFalse(self.generated("> Generated with Claude Code"))
		# A list item renders as the line itself.
		self.assertTrue(self.generated("- Generated with Claude Code"))
		self.assertTrue(self.generated("- \U0001f916 Generated with Claude Code"))
		self.assertFalse(self.generated('- "Generated with Claude Code" blocks'))
		self.assertFalse(self.generated("\u201cGenerated with Claude Code\u201d"))
		self.assertFalse(self.generated(
			"```\nGenerated with Claude Code\n```\nafter"))
		self.assertTrue(self.generated(
			"```\ncode\n```\nGenerated with Claude Code"))
		self.assertFalse(self.generated("> quote\n> Generated with Claude Code"))
		self.assertFalse(self.generated(
			"- ```sh\n  Generated with Claude Code\n  ```"))

	def test_generated_line_after_odd_fences(self):
		# A fence inside a list item closes on its indented closing fence.
		self.assertTrue(self.generated(
			"- ```sh\n  make\n  ```\n\nGenerated with Claude Code"))
		# Inline code: a backtick fence's info string has no backtick.
		self.assertTrue(self.generated(
			"```x``` is inline\n\nGenerated with Claude Code"))
		# Four spaces of indent: an indented code block, not a fence.
		self.assertTrue(self.generated(
			"    ```\n\nGenerated with Claude Code"))
		# A closing fence must have nothing after it.
		self.assertFalse(self.generated(
			"```\n``` not closed\nGenerated with Claude Code\n```"))

	def test_generated_line_after_container_ends(self):
		# Fenced code has no lazy continuation: a line outside the quote or
		# list item ends the fence and shows as text.
		self.assertTrue(self.generated("> ```\n\U0001f916 Generated with "
			"[Claude Code](https://claude.com)\n> ```"))
		self.assertTrue(self.generated("- ```\nGenerated with Claude Code"))
		self.assertFalse(self.generated(
			"> ```\n> Generated with Claude Code\n> ```\ntext"))

	def test_generated_line_emphasis_and_links(self):
		self.assertTrue(self.generated("_Generated with Claude Code_"))
		self.assertTrue(self.generated("**Generated** with Claude Code"))
		self.assertTrue(self.generated("[Generated](x) with Claude Code"))
		self.assertTrue(self.generated("~~Generated~~ with ~Claude~ Code"))

	def test_generated_line_line_endings(self):
		self.assertTrue(self.generated("text\rGenerated with Claude Code"))
		self.assertTrue(self.generated(
			"```\r\ncode\r\n```\r\nGenerated with Claude Code\r\n"))

	def test_generated_line_comments(self):
		self.assertFalse(self.generated(
			"<!--\nGenerated with Claude Code\n-->\ntext"))
		self.assertFalse(self.generated(
			"<!-- Generated with Claude Code -->"))
		self.assertTrue(self.generated(
			"<!-- note -->Generated with Claude Code"))
		self.assertTrue(self.generated(
			"<!--\nnote\n-->\nGenerated with Claude Code"))
		# Inside fenced code a comment marker is code.
		self.assertTrue(self.generated(
			"```\n<!--\n```\nGenerated with Claude Code"))

	def test_generated_line_prose_mention(self):
		# The words as the start of a sentence are the line; a mention must
		# be quoted or in code (docs/REVIEW-RULES.md, R4).
		self.assertTrue(self.generated(
			"Generated with Claude Code lines now fail the policy check."))
		self.assertTrue(self.generated(
			"- Generated with Claude Code lines now fail the policy check."))
		self.assertFalse(self.generated(
			'"Generated with Claude Code" lines now fail the policy check.'))
		self.assertFalse(self.generated(
			"`Generated with Claude Code` lines now fail the policy check."))

	def test_generated_line_is_fast(self):
		size = 65536
		inputs = [
			"\U0001f916" * size,
			"\U0001f916" + "Claude " * (size // 7),
			"<" * size,
			"<!--" * (size // 4),
			"<a" * (size // 2),
			"[" * size,
			"[a](" * (size // 4),
			"- " * (size // 2) + "x",
			"> " * (size // 2) + "x",
			"1. " * (size // 3) + "x",
			"```\n" * (size // 4),
			"> ```\n" * (size // 6),
			"&" * size,
			"*_~" * (size // 3),
			"Generated with " + " " * size,
			"Generated with Claude Code(" + "x" * size,
			"Generated " * (size // 10),
			"\r" * size,
			("Generated with Claude Code lines\n" * (size // 32)),
		]
		for text in inputs:
			start = time.perf_counter()
			policy.has_generated_line(text)
			elapsed = time.perf_counter() - start
			self.assertLess(elapsed, 1.0, repr(text[:20]))

	def test_generated_line_disguised(self):
		self.assertTrue(self.generated(
			"<sub>Generated with Claude Code</sub>"))
		self.assertTrue(self.generated("Generated&nbsp;with Claude Code"))
		self.assertTrue(self.generated("Generated with Claude\u200b Code"))
		self.assertTrue(self.generated("Generated with Claude Code, " + "x" * 100))
		# The emoji line must say Generated or Claude Code.
		self.assertFalse(self.generated(
			"\U0001f916 Claude reviewed the kernel diff: no findings"))
		self.assertTrue(self.generated("\U0001f916 Made with Claude Code"))


class ReviewRulesRepository(unittest.TestCase):
	"""R1, R2 and R4 on a pull request in a test repository."""

	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		self.root = self.tmp.name
		git(self.root, "init", "-q")
		write(self.root, "distro/demo/notes.txt",
			[f"line {n}" for n in range(300)])
		commit(self.root, "base")

	def tearDown(self):
		self.tmp.cleanup()

	def run_check(self, labels=(), body=None):
		old = os.getcwd()
		os.chdir(self.root)
		try:
			report = policy.check("HEAD~1", "HEAD", set(labels), body,
				"Demo - a test")
		finally:
			os.chdir(old)
		return report

	def found(self, report, check):
		return [f for f in report.findings if f.check == check]

	def test_size_counts_removed_lines(self):
		# 300 lines removed, 300 added: 600 changed lines.
		write(self.root, "distro/demo/notes.txt",
			[f"other {n}" for n in range(300)])
		commit(self.root, "rewrite")
		report = self.run_check()
		self.assertTrue(any("600 changed lines" in note
			for note in report.notes), report.notes)

	def test_new_file_license_any_type(self):
		write(self.root, "scripts/demo.py", ["#!/usr/bin/env python3",
			"# SPDX-License-Identifier: GPL-2.0-only", "print(1)"])
		write(self.root, "docs/demo.md", ["<!--",
			"SPDX-License-Identifier: GPL-3.0-or-later", "-->", "text"])
		commit(self.root, "add files")
		found = self.found(self.run_check(), "review-new-file-license")
		self.assertEqual(sorted(f.path for f in found),
			["docs/demo.md", "scripts/demo.py"])
		self.assertEqual(self.found(self.run_check({"third-party-import"}),
			"review-new-file-license"), [])

	def test_generated_line_in_commit(self):
		write(self.root, "distro/demo/notes.txt", ["changed"])
		commit(self.root, "Demo - change\n\nGenerated with Claude Code")
		self.assertEqual(len(self.found(self.run_check(),
			"review-generated-line")), 1)
		# Someone else's history is not checked.
		self.assertEqual(self.found(self.run_check({"upstream-merge"}),
			"review-generated-line"), [])
		self.assertEqual(self.found(self.run_check({"third-party-import"}),
			"review-generated-line"), [])


# The format check demo of 14 Dec 2026 (#5529): the planted function at line
# 121 of distro/network/IPv6DadPacket.h, as git clang-format --diff shows it,
# with three lines of context.
DEMO_FORMAT_DIFF = """\
diff --git a/distro/network/IPv6DadPacket.h b/distro/network/IPv6DadPacket.h
--- a/distro/network/IPv6DadPacket.h
+++ b/distro/network/IPv6DadPacket.h
@@ -116,8 +116,13 @@
 }
\x20
\x20
-
 static inline int
-r5_format_demo(int a,int b){ if(a>b) return a; return b; }
+r5_format_demo(int a, int b)
+{
+\tif (a > b)
+\t\treturn a;
+\treturn b;
+}
+
\x20
 #endif\t// R5_IPV6_DAD_PACKET_H
"""


class FormatSuggestions(unittest.TestCase):
	"""check-format.py's reading of git clang-format --diff."""

	@classmethod
	def setUpClass(cls):
		spec = importlib.util.spec_from_file_location("check_format",
			os.path.join(HERE, "check-format.py"))
		cls.format = importlib.util.module_from_spec(spec)
		spec.loader.exec_module(cls.format)

	def test_demo(self):
		self.assertEqual(self.format.suggestions(DEMO_FORMAT_DIFF), [
			("distro/network/IPv6DadPacket.h", 119, 1, "", ""),
			("distro/network/IPv6DadPacket.h", 121, 1,
				"r5_format_demo(int a,int b){ if(a>b) return a; return b; }",
				"r5_format_demo(int a, int b)\n{\n\tif (a > b)\n\t\treturn a;"
				"\n\treturn b;\n}\n"),
		])

	def test_lines_that_look_like_headers(self):
		diff = ("--- a/distro/x.c\n+++ b/distro/x.c\n"
			"@@ -3,2 +3,2 @@\n"
			"--- old comment\n"
			"-int a;\n"
			"+++ new comment\n"
			"+int b;\n")
		self.assertEqual(self.format.suggestions(diff), [
			("distro/x.c", 3, 2, "-- old comment\nint a;",
				"++ new comment\nint b;")])

	def test_insertion(self):
		diff = ("--- a/distro/x.c\n+++ b/distro/x.c\n"
			"@@ -4,0 +5,1 @@\n"
			"+\n")
		self.assertEqual(self.format.suggestions(diff),
			[("distro/x.c", 5, 0, "", "")])

	def test_escaping(self):
		self.assertEqual(self.format.escape_property("a,b:c%"),
			"a%2Cb%3Ac%25")


class AppsRepository(unittest.TestCase):
	"""--apps: a checkout of r5-apps, which has no distro/ and no haiku/."""

	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		self.root = self.tmp.name
		git(self.root, "init", "-q")
		write(self.root, "README.md", ["apps"])
		commit(self.root, "base")

	def tearDown(self):
		self.tmp.cleanup()

	def run_policy(self, *args):
		environment = dict(os.environ, PR_TITLE="Apps - a demo",
			PR_BODY="## How this was tested\n\nHere.")
		result = subprocess.run([sys.executable,
			os.path.join(HERE, "check-pr-policy.py"), *args, "HEAD~1", "HEAD"],
			cwd=self.root, env=environment, capture_output=True, text=True,
			encoding="utf-8")
		return result.returncode, result.stdout

	def test_good_file_passes(self):
		write(self.root, "demo/src/Demo.cpp",
			["// SPDX-License-Identifier: MIT", "", "int gDemo = 1;"])
		commit(self.root, "add a demo")
		status, output = self.run_policy("--apps")
		self.assertEqual(status, 0, output)
		self.assertIn("PASS haiku-style: 1 files checked", output)
		self.assertNotIn("pebble-one-source", output)
		# Without --apps the files of r5os are missing.
		self.assertEqual(self.run_policy()[0], 1)

	def test_style_and_name_are_checked(self):
		write(self.root, "demo/src/Demo.cpp",
			["// SPDX-License-Identifier: MIT", "", "int gDemo[] = {",
			"    1", "};", 'const char* kText = "Welcome to Haiku";'])
		commit(self.root, "add a demo")
		status, output = self.run_policy("--apps")
		self.assertEqual(status, 1, output)
		self.assertIn("FAIL indent-tabs demo/src/Demo.cpp:4", output)
		self.assertIn("FAIL product-name demo/src/Demo.cpp:6", output)

	def test_own_exceptions(self):
		write(self.root, "scripts/check-product-name-allow.tsv",
			["demo/src/Demo.cpp\tWelcome to Haiku\ta quote"])
		write(self.root, "demo/src/Demo.cpp",
			["// SPDX-License-Identifier: MIT", "",
			'const char* kText = "Welcome to Haiku";'])
		commit(self.root, "add a demo")
		status, output = self.run_policy("--apps")
		self.assertEqual(status, 0, output)


class LayerInsideCheck(unittest.TestCase):
	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		self.root = self.tmp.name
		git(self.root, "init", "-q")
		layer = "distro/graphics/linux-layer/"
		write(self.root, layer + "include/r5_dma.h", ["int r5;"])
		write(self.root, layer + "include/linux/pci.h", ["int name;"])
		write(self.root, layer + "src/r5_dma.c", ['#include "r5_dma.h"'])
		write(self.root, "distro/graphics/gpu-shell/Card.cpp",
			['#include "r5_core.h"'])
		commit(self.root, "base")

	def tearDown(self):
		self.tmp.cleanup()

	def failures(self, includes):
		write(self.root, "distro/apps/demo/Demo.cpp", includes)
		commit(self.root, "a program")
		old = os.getcwd()
		os.chdir(self.root)
		try:
			report = policy.check("HEAD~1", "HEAD", set())
		finally:
			os.chdir(old)
		return [(finding.path, finding.line) for finding in report.findings
			if finding.check == "layer-inside"]

	def test_layer_shell_and_other_headers_pass(self):
		self.assertEqual(self.failures(["#include <r5_gpu.h>",
			"#include <linux/pci.h>", "// #include <r5_dma.h>"]), [])

	def test_header_of_the_layer_or_the_core_fails(self):
		path = "distro/apps/demo/Demo.cpp"
		self.assertEqual(self.failures(["#include <r5_gpu.h>",
			"#include <r5_dma.h>", ' # include "r5_core.h"']),
			[(path, 2), (path, 3)])


if __name__ == "__main__":
	unittest.main()
