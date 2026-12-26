/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tests NoteRules.cpp on the build computer (tests/run.sh).
 */


#include "../src/NoteRules.cpp"

#include <stdio.h>


static int sFailed = 0;


static void
check(const std::string& got, const std::string& wanted, const char* what)
{
	if (got == wanted)
		return;
	printf("FAIL %s: \"%s\", wanted \"%s\"\n", what, got.c_str(),
		wanted.c_str());
	sFailed++;
}


static std::string
at_caret(const std::string& text, const char* word)
{
	const size_t caret = text.find(word) + strlen(word) / 2;
	return find_address(text, caret, caret);
}


static std::string
selected(const std::string& text)
{
	return find_address(text, 0, text.size());
}


static std::string
links(const std::string& data)
{
	std::string all;
	for (const NoteLink& link : read_old_links(data.data(), data.size()))
		all += link.first + "|" + link.second + ";";
	return all;
}


int
main()
{
	check(note_name("Shopping\nBread"), "Shopping", "first line");
	check(note_name("\n  \n\t Bread,  milk \n"), "Bread, milk", "blank lines");
	check(note_name("1/2 pound"), "1-2 pound", "slash");
	check(note_name("../../etc/passwd"), "-..-etc-passwd", "dots");
	check(note_name("..."), "", "only dots");
	check(note_name(""), "", "empty");
	check(note_name(std::string("a\0b\x7f\x01" "c", 6)), "a b c", "control");
	std::string longName;
	for (int i = 0; i < 40; i++)
		longName += "\xc3\xa9";
	check(note_name("x" + longName), "x" + longName.substr(0, 58),
		"a character is not cut");
	check(note_name(std::string(59, 'a') + " b"), std::string(59, 'a'),
		"no space at the end");

	check(numbered_name("Shopping", 1), "Shopping", "number 1");
	check(numbered_name("Shopping", 12), "Shopping 12", "number 12");
	check(std::to_string(numbered_name(std::string(300, 'a'), 10).size()),
		"255", "length");

	const std::string text = "See (https://example.org/a?b=1), or mail "
		"<me@example.org>. www.haiku-os.org! end.Next $(reboot) "
		"file:///boot javascript:alert(1)";
	check(at_caret(text, "example.org/a"), "https://example.org/a?b=1", "web");
	check(at_caret(text, "me@example"), "mailto:me@example.org", "mail");
	check(at_caret(text, "www.haiku"), "https://www.haiku-os.org", "www");
	check(at_caret(text, "end.Next"), "", "end of a sentence");
	check(at_caret(text, "reboot"), "", "a command");
	check(at_caret(text, "file:///"), "", "file");
	check(at_caret(text, "javascript"), "", "javascript");
	check(selected(" haiku-recipes.org "), "https://haiku-recipes.org",
		"selected host");
	check(selected("two words.org"), "", "selected words");
	check(selected("3.14"), "", "a number");
	check(selected("a@b@c.org"), "", "two at signs");
	check(selected("me@example.org?bcc=x"), "", "mail with fields");
	check(selected("https://"), "", "only a scheme");
	check(find_address("", 0, 0), "", "empty text");
	check(find_address("abc", 9, 12), "", "past the end");
	check(is_safe_address("HTTPS://x") ? "yes" : "no", "yes", "capitals");
	check(is_safe_address("https://x\n") ? "yes" : "no", "no", "line end");

	check(links(""), "", "no links");
	check(links("/a/b:application/x-vnd.c:/a/d:application/x-vnd.c:"),
		"/a/b|application/x-vnd.c;/a/d|application/x-vnd.c;", "two links");
	check(links("/a/at 12:30:application/x-vnd.c:"),
		"/a/at 12:30|application/x-vnd.c;", "a colon in the path");
	check(links(std::string("FOB1\0\0/x:application/y:\0/a:application/b:",
		41)), "/a|application/b;", "a message in front");
	check(links("/a:application/b"), "", "cut off");
	check(links("/a:application/b:/a:application/b:"), "/a|application/b;",
		"twice the same");

	// A tag: what the note has, what it knows of the file, what the file has.
	const auto taken = [](std::string mine, std::string known,
			const std::string& found) {
		const bool changed = take_over(mine, known, found);
		return mine + "|" + known + (changed ? "|new" : "|same");
	};
	check(taken("a", "a", "b"), "b|b|new", "changed in Tracker");
	check(taken("a", "a", ""), "||new", "removed in Tracker");
	check(taken("b", "b", "b"), "b|b|same", "our own write");
	check(taken("mine", "a", "a"), "mine|a|same", "not saved yet");
	check(taken("mine", "a", "b"), "mine|b|same", "changed on both sides");

	if (sFailed > 0)
		return 1;
	printf("note_rules_test: ok\n");
	return 0;
}
