/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// The runs of a picture through a draft and the clipboard: the real
// distro/ui/ImageRuns.h, with the layout of BTextView::FlattenRunArray()
// (distro/desktop/src/kits/interface/TextView.cpp) written out here.

#include "ImageRuns.h"

#include <stdio.h>

using namespace BAppearanceKit;


// As in TextView.cpp, which writes the numbers big-endian; the order does
// not matter for where the alpha is.
struct flattened_text_run {
	int32	offset;
	char	family[64];
	char	style[64];
	float	size;
	float	shear;
	uint16	face;
	uint8	red;
	uint8	green;
	uint8	blue;
	uint8	alpha;
	uint16	_reserved_;
};


struct flattened_text_run_array {
	uint32				magic;
	uint32				version;
	int32				count;
	flattened_text_run	styles[8];
};


static_assert(offsetof(flattened_text_run_array, styles) == kFlatRunsHeader,
	"header");
static_assert(sizeof(flattened_text_run) == kFlatRunSize, "run");
static_assert(offsetof(flattened_text_run, alpha) == kFlatRunAlpha, "alpha");


static int sFailed = 0;
static int sCases = 0;


static void
check(bool passed, const char* what)
{
	sCases++;
	if (!passed) {
		printf("FAILED: %s\n", what);
		sFailed++;
	}
}


static void
flatten(const text_run_array& runs, flattened_text_run_array& flat)
{
	flat = flattened_text_run_array();
	flat.count = runs.count;
	for (int32 i = 0; i < runs.count; i++) {
		flat.styles[i].offset = runs.runs[i].offset;
		flat.styles[i].size = runs.runs[i].font.Size();
		flat.styles[i].red = runs.runs[i].color.red;
		flat.styles[i].green = runs.runs[i].color.green;
		flat.styles[i].blue = runs.runs[i].color.blue;
		flat.styles[i].alpha = 255;
	}
}


static void
unflatten(const flattened_text_run_array& flat, text_run_array& runs)
{
	runs.count = flat.count;
	for (int32 i = 0; i < flat.count; i++) {
		runs.runs[i].offset = flat.styles[i].offset;
		runs.runs[i].font.SetSize(flat.styles[i].size);
		runs.runs[i].color = make_color(flat.styles[i].red,
			flat.styles[i].green, flat.styles[i].blue, flat.styles[i].alpha);
	}
}


static void
add_run(text_run_array& runs, int32 offset, float size, rgb_color color)
{
	text_run& run = runs.runs[runs.count++];
	run.offset = offset;
	run.font.SetSize(size);
	run.color = color;
}


int
main()
{
	// "ab", a picture of three spaces, "cd", a second picture of one.
	const char* text = "ab\xE2\x80\x83\xE2\x80\x83\xE2\x80\x8A" "cd"
		"\xE2\x80\x83";
	const int32 kLarge = 0x012345;
	text_run_array runs;
	runs.count = 0;
	add_run(runs, 0, 12, make_color(0, 0, 0));
	add_run(runs, 2, 80.5f, image_color(1));
	add_run(runs, 11, 12, make_color(200, 10, 10));
	add_run(runs, 13, 40, image_color(kLarge));
	std::map<int32, float> sizes;
	sizes[1] = 80.5f;
	sizes[kLarge] = 40;

	// A draft and the clipboard: every run comes back as it was.
	flattened_text_run_array flat;
	flatten(runs, flat);
	mark_flat_image_runs(&flat, &runs);
	text_run_array back;
	unflatten(flat, back);
	check(image_id(back.runs[0].color) == -1, "text is text");
	check(image_id(back.runs[1].color) == 1, "first picture");
	check(image_id(back.runs[2].color) == -1, "coloured text is text");
	check(back.runs[2].color.alpha == 255, "text keeps its alpha");
	check(image_id(back.runs[3].color) == kLarge, "second picture");

	// A draft from before: no run names a picture, and both are found.
	flatten(runs, flat);
	unflatten(flat, back);
	check(image_id(back.runs[1].color) == -1, "the old draft lost it");
	find_image_runs(&back, text, sizes);
	check(image_id(back.runs[0].color) == -1, "old: text is text");
	check(image_id(back.runs[1].color) == 1, "old: first picture");
	check(image_id(back.runs[2].color) == -1, "old: coloured text is text");
	check(image_id(back.runs[3].color) == kLarge, "old: last picture");

	// The colour of a picture's number is not enough.
	unflatten(flat, back);
	back.runs[1].font.SetSize(12);
	find_image_runs(&back, text, sizes);
	check(image_id(back.runs[1].color) == -1, "another font size");

	unflatten(flat, back);
	find_image_runs(&back, "ab" "123456789" "cd" "\xE2\x80\x83", sizes);
	check(image_id(back.runs[1].color) == -1, "not spaces");
	check(image_id(back.runs[3].color) == kLarge, "the other still is");

	unflatten(flat, back);
	std::map<int32, float> none;
	find_image_runs(&back, text, none);
	check(image_id(back.runs[1].color) == -1, "no such picture saved");

	// Runs that do not fit the text (a damaged draft) are left alone.
	unflatten(flat, back);
	find_image_runs(&back, "ab", sizes);
	check(image_id(back.runs[1].color) == -1, "past the end");
	unflatten(flat, back);
	back.runs[1].offset = -4;
	find_image_runs(&back, text, sizes);
	check(image_id(back.runs[1].color) == -1, "before the start");

	if (sFailed > 0)
		return 1;
	printf("ok image runs %d cases\n", sCases);
	return 0;
}
