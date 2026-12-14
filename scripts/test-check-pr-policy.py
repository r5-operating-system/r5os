#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Tests for the spdx-snippet, snippet-placement, haiku-style, indent-tabs,
ported-from-pair, subject-length and tested-section checks of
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

	def test_space_indented(self):
		self.assertTrue(policy.space_indented("    foo();"))
		self.assertTrue(policy.space_indented("\t  foo();"))
		self.assertFalse(policy.space_indented("\tfoo();"))
		self.assertFalse(policy.space_indented("\t * comment"))
		self.assertFalse(policy.space_indented(" */"))
		self.assertFalse(policy.space_indented("   "))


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
		git(self.root, "checkout", "-q", "-")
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

	def findings(self, path, lines):
		text = "\n".join(lines) + "\n"
		return [(check, number) for check, number, _message in
			policy.review_rule_findings(path, text, set(range(1, len(lines) + 1)))]

	def test_each_rule_fires(self):
		found = self.findings("distro/kernel/src/demo/Demo.cpp", [
			"\tchar buffer[4096];",
			"\tif (fIcon != NULL)",
			"\t\tdelete fIcon;",
			"\treturn (a + b);",
			"// printf(\"x\");",
			"#if 0",
			"\tif ((status = Foo()) != B_OK)",
			"\tif (!strcmp(a, b))",
			"\tBAutolock locker(fLock);",
		])
		self.assertEqual(found, [
			("review-kernel-stack", 1),
			("review-null-before-delete", 2),
			("review-return-parens", 4),
			("review-dead-code", 5),
			("review-dead-code", 6),
			("review-assign-in-condition", 7),
			("review-compare-result", 8),
			("review-bautolock", 9),
		])

	def test_good_code_passes(self):
		self.assertEqual(self.findings("distro/kernel/src/demo/Demo.cpp", [
			"\tchar name[64];",
			"\tdelete fIcon;",
			"\treturn (a + b) * c;",
			"\treturn a;",
			"\t// This explains the next line.",
			"\tif (strcmp(a, b) == 0)",
			"\tif (status != B_OK)",
			"\tAutoLocker<BLocker> locker(fLock);",
		]), [])

	def test_stack_rule_only_in_kernel_code(self):
		self.assertEqual(self.findings("distro/apps/demo/Demo.cpp",
			["\tchar buffer[4096];"]), [])

	def test_title(self):
		self.assertTrue(policy.PR_TITLE_RE.match(
			"Disks - USB sticks open without a question"))
		self.assertFalse(policy.PR_TITLE_RE.match("fix usb sticks"))
		self.assertTrue(policy.GENERATED_LINE_RE.search(
			"text\n\U0001f916 Generated with [Claude Code](https://claude.com)"))
		self.assertTrue(policy.GENERATED_LINE_RE.search(
			"text\n\nGenerated with Claude Code\n"))
		# Quoting the rule in a sentence is not the line itself.
		self.assertFalse(policy.GENERATED_LINE_RE.search(
			'Only R4, the "Generated with Claude Code" line, blocks.'))


if __name__ == "__main__":
	unittest.main()
