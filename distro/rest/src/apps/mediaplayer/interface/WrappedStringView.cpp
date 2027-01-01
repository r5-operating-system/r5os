/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "WrappedStringView.h"

#include <Font.h>

#include <algorithm>


WrappedStringView::WrappedStringView(const char* name, const char* text)
	:
	BStringView(name, "", B_WILL_DRAW | B_FRAME_EVENTS),
	fWhole(text),
	fWidth(0)
{
	BStringView::SetText(text);
}


void
WrappedStringView::FrameResized(float width, float height)
{
	BStringView::FrameResized(width, height);
	_Wrap(width);
}


void
WrappedStringView::SetText(const char* text)
{
	if (fWhole == text)
		return;
	fWhole = text;
	_Wrap(Bounds().Width());
}


void
WrappedStringView::_Wrap(float width)
{
	// Before the first layout there is no width: FrameResized() follows.
	BString lines(fWhole);
	if (width > 20) {
		BFont font;
		GetFont(&font);
		lines = "";
		BString rest(fWhole);
		while (font.StringWidth(rest) > width) {
			// the most characters that fit, never none
			const int32 count = rest.CountChars();
			int32 fits = 1;
			int32 tooMany = count;
			while (tooMany - fits > 1) {
				const int32 middle = (fits + tooMany) / 2;
				BString part;
				rest.CopyCharsInto(part, 0, middle);
				if (font.StringWidth(part) <= width)
					fits = middle;
				else
					tooMany = middle;
			}
			BString line;
			rest.CopyCharsInto(line, 0, fits);
			const int32 place = std::max(line.FindLast(' '),
				line.FindLast('/'));
			if (place > 0)
				line.Truncate(place + 1);
			rest.Remove(0, line.Length());
			lines << line << '\n';
			if (count <= 1)
				break;
		}
		lines << rest;
	}
	if (lines == BStringView::Text())
		return;
	BStringView::SetText(lines);
	// The width can be the same with another number of lines.
	InvalidateLayout();
}
