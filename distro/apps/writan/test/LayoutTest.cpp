/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Writan's layout test: Latin, Arabic, Hebrew and CJK paragraphs at fixed
 * widths. Portable: it runs on R5 (WritanLayoutTest) and on the build host.
 *
 *	WritanLayoutTest [font folder ...]
 *
 * Without folders it reads R5's system and user font folders. Exit code 0
 * when every check passes.
 */


#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "FontFiles.h"
#include "TextLayout.h"


using namespace Writan;


static int sFailures = 0;
static int sChecks = 0;


static void
check(bool condition, const char* test, const char* what)
{
	sChecks++;
	if (!condition) {
		sFailures++;
		printf("  FAIL %s: %s\n", test, what);
	}
}


static ParagraphInput
input(const std::string& text, const char* family, float size, float width,
	int32_t alignment = kAlignLeft)
{
	ParagraphInput in;
	in.text = text;
	LayoutRun run;
	run.start = 0;
	run.end = text.size();
	run.family = family;
	run.face = 0;
	run.size = size;
	in.runs.push_back(run);
	in.width = width;
	in.alignment = alignment;
	return in;
}


static std::string
repeat(const std::string& text, int count)
{
	std::string result;
	for (int i = 0; i < count; i++)
		result += text;
	return result;
}


// Lines cover the text in order, fit the width, and the caret goes there
// and back at every character boundary.
static void
common_checks(const char* test, const ParagraphLayout& layout, float width)
{
	const ParagraphInput& in = layout.Input();
	int32_t length = in.text.size();
	check(layout.CountLines() > 0, test, "has lines");
	int32_t expected = 0;
	bool fits = true;
	bool contiguous = true;
	for (int32_t i = 0; i < layout.CountLines(); i++) {
		const LayoutLine& line = layout.LineAt(i);
		if (line.start != expected)
			contiguous = false;
		expected = line.end;
		if (line.right - line.left > width + 0.01f
			|| line.left < -0.01f || line.right > width + 0.01f)
			fits = false;
	}
	check(contiguous && expected == length, test, "lines cover the text");
	check(fits, test, "every line fits the width");

	int32_t roundTrips = 0;
	int32_t failures = 0;
	for (int32_t offset = 0; offset <= length;
			offset = layout.NextCharacter(offset)) {
		int32_t line = layout.LineFor(offset);
		if (offset == layout.LineStartOffset(line)
			|| offset < layout.LineEndOffset(line)) {
			float x = layout.CaretX(offset);
			int32_t back = layout.OffsetAt(line, x);
			roundTrips++;
			// Where two directions meet, two offsets share one place.
			if (back != offset && fabsf(layout.CaretX(back) - x) > 0.01f) {
				if (failures < 3) {
					printf("    %s: offset %d (line %d) x %.2f back %d\n",
						test, (int)offset, (int)line, x, (int)back);
				}
				failures++;
			}
		}
		if (offset == length)
			break;
	}
	char what[128];
	snprintf(what, sizeof(what), "caret there and back (%d of %d)",
		roundTrips - failures, roundTrips);
	check(failures == 0, test, what);
}


static void
print_lines(const char* test, const ParagraphLayout& layout)
{
	printf("  %s: %d lines, %s, height %.1f\n", test, layout.CountLines(),
		layout.IsRightToLeft() ? "right to left" : "left to right",
		layout.Height());
}


int
main(int argc, char** argv)
{
	FontFiles fonts;
	if (argc > 1) {
		for (int i = 1; i < argc; i++)
			fonts.AddDirectory(argv[i]);
	} else {
		fonts.AddDirectory("/boot/system/data/fonts");
		fonts.AddDirectory("/boot/system/non-packaged/data/fonts");
		fonts.AddDirectory("/boot/home/config/data/fonts");
		fonts.AddDirectory("/boot/home/config/non-packaged/data/fonts");
	}
	printf("Writan layout test, %d font faces\n", (int)fonts.CountFaces());
	check(fonts.Find("Noto Serif", 0) != NULL, "fonts", "Noto Serif");
	check(fonts.Find("Noto Serif", kBoldFace) != NULL
		&& fonts.Find("Noto Serif", kBoldFace)->weight >= 600, "fonts",
		"Noto Serif bold");

	// Latin, left and justified, 11 points in 200 points.
	{
		const char* test = "Latin";
		std::string text = repeat(
			"The quick brown fox jumps over the lazy dog. ", 4);
		ParagraphLayout layout;
		layout.Layout(input(text, "Noto Serif", 11, 200), fonts);
		print_lines(test, layout);
		common_checks(test, layout, 200);
		check(layout.CountLines() >= 4, test, "wraps into several lines");
		check(!layout.IsRightToLeft(), test, "left to right");
		bool atSpaces = true;
		for (int32_t i = 1; i < layout.CountLines(); i++) {
			int32_t start = layout.LineAt(i).start;
			if (text[start - 1] != ' ')
				atSpaces = false;
		}
		check(atSpaces, test, "breaks after spaces (UAX #14)");
		bool simple = true;
		for (int32_t i = 0; i < layout.CountLines(); i++) {
			for (size_t r = 0; r < layout.LineAt(i).runs.size(); r++)
				simple = simple && layout.LineAt(i).runs[r].simple;
		}
		check(simple, test, "drawn as text (simple runs)");

		ParagraphLayout justified;
		justified.Layout(input(text, "Noto Serif", 11, 200, kAlignJustify),
			fonts);
		bool full = true;
		for (int32_t i = 0; i + 1 < justified.CountLines(); i++) {
			if (fabsf(justified.LineAt(i).right - 200) > 0.05f)
				full = false;
		}
		check(full, "Latin justified", "lines end at the right edge");
		common_checks("Latin justified", justified, 200);
	}

	// Arabic: right to left, joined forms, from the fallback font.
	{
		const char* test = "Arabic";
		std::string text = repeat(
			"\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7 "
			"\xd8\xa8\xd8\xa7\xd9\x84\xd8\xb9\xd8\xa7\xd9\x84\xd9\x85\xd8\x8c "
			"\xd9\x87\xd8\xb0\xd8\xa7 \xd9\x86\xd8\xb5 "
			"\xd8\xb9\xd8\xb1\xd8\xa8\xd9\x8a ", 4);
		ParagraphLayout layout;
		layout.Layout(input(text, "Noto Serif", 12, 180), fonts);
		print_lines(test, layout);
		common_checks(test, layout, 180);
		check(layout.IsRightToLeft(), test, "right to left (UAX #9)");
		check(layout.CountLines() >= 2, test, "wraps");
		bool shaped = false;
		bool arabicFont = true;
		for (int32_t i = 0; i < layout.CountLines(); i++) {
			const LayoutLine& line = layout.LineAt(i);
			for (size_t r = 0; r < line.runs.size(); r++) {
				if (!line.runs[r].simple)
					shaped = true;
				if (line.runs[r].face == NULL || line.runs[r].face->family
						.find("Arabic") == std::string::npos)
					arabicFont = false;
			}
		}
		check(arabicFont, test, "an Arabic font (fallback)");
		check(shaped, test, "joined forms (shaped runs)");
		check(fabsf(layout.LineAt(0).right - 180) < 0.05f, test,
			"starts at the right edge");
	}

	// Hebrew: right to left, letters as they are.
	{
		const char* test = "Hebrew";
		std::string text = repeat(
			"\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d \xd7\xa2\xd7\x95\xd7\x9c\xd7\x9d, "
			"\xd7\x96\xd7\x94\xd7\x95 \xd7\x98\xd7\xa7\xd7\xa1\xd7\x98 ", 5);
		ParagraphLayout layout;
		layout.Layout(input(text, "Noto Sans", 12, 160), fonts);
		print_lines(test, layout);
		common_checks(test, layout, 160);
		check(layout.IsRightToLeft(), test, "right to left");
		check(layout.CountLines() >= 2, test, "wraps");
		check(fabsf(layout.LineAt(0).right - 160) < 0.05f, test,
			"starts at the right edge");
		// The first letter (shin) is drawn rightmost on the first line.
		float shin = layout.CaretX(0);
		check(shin > layout.CaretX(layout.NextCharacter(0)), test,
			"reads from right to left");
	}

	// Mixed: Hebrew inside an English line.
	{
		const char* test = "Mixed";
		std::string text = "Hello \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d world";
		ParagraphLayout layout;
		layout.Layout(input(text, "Noto Sans", 12, 400), fonts);
		print_lines(test, layout);
		common_checks(test, layout, 400);
		check(!layout.IsRightToLeft(), test, "left to right paragraph");
		const LayoutLine& line = layout.LineAt(0);
		bool order = line.runs.size() >= 3 && !line.runs.front().rtl
			&& !line.runs.back().rtl;
		bool middle = false;
		for (size_t r = 0; r < line.runs.size(); r++)
			middle = middle || line.runs[r].rtl;
		check(order && middle, test, "Hebrew run between English runs");
		// Shin (byte 6) is right of the next Hebrew letter.
		check(layout.CaretX(6) > layout.CaretX(8), test,
			"Hebrew reads right to left inside");
	}

	// CJK: breaks between characters, no spaces.
	{
		const char* test = "CJK";
		std::string text = repeat(
			"\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x81\xae"
			"\xe3\x83\x86\xe3\x82\xad\xe3\x82\xb9\xe3\x83\x88\xe3\x80\x82", 4);
		ParagraphLayout layout;
		layout.Layout(input(text, "Noto Serif", 12, 100), fonts);
		print_lines(test, layout);
		common_checks(test, layout, 100);
		check(layout.CountLines() >= 3, test, "wraps without spaces");
		bool cjkFont = true;
		for (int32_t i = 0; i < layout.CountLines(); i++) {
			const LayoutLine& line = layout.LineAt(i);
			for (size_t r = 0; r < line.runs.size(); r++) {
				if (line.runs[r].face == NULL || line.runs[r].face->family
						.find("CJK") == std::string::npos)
					cjkFont = false;
			}
		}
		check(cjkFont, test, "a CJK font (fallback)");
		bool noLeadingStop = true;
		for (int32_t i = 1; i < layout.CountLines(); i++) {
			// U+3002 (ideographic full stop) never starts a line.
			if (text.compare(layout.LineAt(i).start, 3, "\xe3\x80\x82") == 0)
				noLeadingStop = false;
		}
		check(noLeadingStop, test, "no line starts with a full stop");
	}

	// A forced line break (U+2028) and an empty paragraph.
	{
		const char* test = "Breaks";
		std::string text = "One\xe2\x80\xa8Two";
		ParagraphLayout layout;
		layout.Layout(input(text, "Noto Serif", 11, 400), fonts);
		check(layout.CountLines() == 2, test, "U+2028 starts a new line");
		check(layout.LineEndOffset(0) == 3, test,
			"the caret stays before the break");
		ParagraphLayout empty;
		empty.Layout(input("", "Noto Serif", 11, 400), fonts);
		check(empty.CountLines() == 1 && empty.Height() > 11, "Empty",
			"one line of the font's height");
	}

	printf("%d checks, %d failed: %s\n", sChecks, sFailures,
		sFailures == 0 ? "PASS" : "FAIL");
	return sFailures == 0 ? 0 : 1;
}
