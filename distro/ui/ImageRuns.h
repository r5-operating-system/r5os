/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5UI_IMAGE_RUNS_H
#define R5UI_IMAGE_RUNS_H


// The runs of BRichTextView's pictures, private to libr5ui. Checked on the
// host by scripts/test-image-runs.cpp.
//
// A picture is a group of spaces in the text: em spaces, then hair spaces
// for the last bit of its width. Their run has the picture's height as its
// line height, and a colour that names the picture: its number in red,
// green and blue, with an alpha of its own, which no text colour has.


#include <TextView.h>

#include <math.h>
#include <string.h>

#include <map>


namespace BAppearanceKit {


static const char* const kEmSpace = "\xE2\x80\x83";
static const char* const kHairSpace = "\xE2\x80\x8A";
static const int32 kImageCharLength = 3;
static const uint8 kImageAlpha = 7;
static const int32 kMaxImageID = 0xffffff;

// Where BTextView::FlattenRunArray() puts the alpha of a run (Be Book,
// "BTextView"): a header of 12 bytes, and 148 bytes for a run.
static const size_t kFlatRunsHeader = 12;
static const size_t kFlatRunSize = 148;
static const size_t kFlatRunAlpha = 145;


inline rgb_color
image_color(int32 id)
{
	return make_color((id >> 16) & 0xff, (id >> 8) & 0xff, id & 0xff,
		kImageAlpha);
}


//! The picture that `color` names, or -1 for the colour of text.
inline int32
image_id(rgb_color color)
{
	if (color.alpha != kImageAlpha)
		return -1;
	return ((int32)color.red << 16) | ((int32)color.green << 8) | color.blue;
}


/*!	Puts back the alpha of the pictures in `flat`, which
	BTextView::FlattenRunArray() made of `runs`: it writes 255 for every run,
	and then no run names a picture.
*/
inline void
mark_flat_image_runs(void* flat, const text_run_array* runs)
{
	uint8* bytes = (uint8*)flat;
	for (int32 i = 0; i < runs->count; i++) {
		if (image_id(runs->runs[i].color) >= 0) {
			bytes[kFlatRunsHeader + i * kFlatRunSize + kFlatRunAlpha]
				= kImageAlpha;
		}
	}
}


/*!	Names the pictures again in the runs of `text` that were saved without
	their alpha (drafts from before 23 Dec 2026). `sizes` has the number and
	the font size of each picture that was saved with the text. A run is one
	of them only when its colour is that number, its font has that size, and
	it holds nothing but a picture's spaces; other text stays as it is.
*/
inline void
find_image_runs(text_run_array* runs, const char* text,
	const std::map<int32, float>& sizes)
{
	int32 length = (int32)strlen(text);
	for (int32 i = 0; i < runs->count; i++) {
		text_run& run = runs->runs[i];
		if (run.color.alpha != 255)
			continue;
		rgb_color named = run.color;
		named.alpha = kImageAlpha;
		int32 id = image_id(named);
		std::map<int32, float>::const_iterator found = sizes.find(id);
		if (found == sizes.end()
			|| fabsf(found->second - run.font.Size()) > 0.01f) {
			continue;
		}
		int32 end = i + 1 < runs->count ? runs->runs[i + 1].offset : length;
		if (run.offset < 0 || end > length || run.offset >= end
			|| (end - run.offset) % kImageCharLength != 0) {
			continue;
		}
		bool spaces = true;
		for (int32 at = run.offset; spaces && at < end;
				at += kImageCharLength) {
			spaces = memcmp(text + at, kEmSpace, kImageCharLength) == 0
				|| memcmp(text + at, kHairSpace, kImageCharLength) == 0;
		}
		if (spaces)
			run.color = named;
	}
}


}	// namespace BAppearanceKit


#endif	// R5UI_IMAGE_RUNS_H
