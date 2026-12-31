/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */


#include "DurationView.h"

#include <LayoutUtils.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <math.h>
#include <string.h>

#include <String.h>
// SPDX-SnippetEnd

#include "DurationToString.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "TransportButton.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// the minus sign, as wide as a digit
#define B_UTF8_MINUS "\xe2\x88\x92"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
DurationView::DurationView(const char* name, uint32 mode)
	:
	BStringView(name, ""),
	fMode(mode),
	fPosition(0),
	fDuration(0),
	fDisplayDuration(-1)
{
	SetSymbolScale(1.0f);

	SetAlignment(mode == kTimeElapsed ? B_ALIGN_LEFT : B_ALIGN_RIGHT);

	_Update();
}


/*!	With alpha, for the glass behind it. */
void
DurationView::Draw(BRect updateRect)
{
	(void)updateRect;
	font_height metrics;
	GetFontHeight(&metrics);
	const float width = StringWidth(Text());
	const float x = Alignment() == B_ALIGN_RIGHT
		? Bounds().right + 1 - ceilf(width) : 0;
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	SetHighColor(player_ink(this));
	DrawString(Text(), BPoint(x, roundf((Bounds().Height() + 1
		+ metrics.ascent - metrics.descent) / 2)));
	PopState();
}


/*!	A click on what is left shows the whole length, and back. The time that
	has passed stays.
*/
void
DurationView::MouseDown(BPoint where)
{
	(void)where;
	if (fMode == kTimeToFinish)
		SetMode(kDuration);
	else if (fMode == kDuration)
		SetMode(kTimeToFinish);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BSize
DurationView::MinSize()
{
	BSize size;
	char string[64];
	// The widest it gets, so the seek line keeps its place. The length of a
	// stream is not known: there the time that has passed is the longest.
	duration_to_string(int32(max_c(fPosition, fDuration) / 1000000LL), string,
		sizeof(string));
	BString widest(string);
	if (fMode != kTimeElapsed)
		widest.Prepend(B_UTF8_MINUS);
	size.width = ceilf(StringWidth(widest));
	font_height fontHeight;
	GetFontHeight(&fontHeight);
	size.height = ceilf(fontHeight.ascent) + ceilf(fontHeight.descent);
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), size);
}
// SPDX-SnippetEnd


BSize
DurationView::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), MinSize());
}


bigtime_t
DurationView::TimeDuration()
{
	return fDuration;
}


// #pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	How many digits a time has, so that the width follows only when that
	changes.
*/
static size_t
time_length(bigtime_t time)
{
	char string[64];
	duration_to_string(int32(time / 1000000LL), string, sizeof(string));
	return strlen(string);
}


void
DurationView::Update(bigtime_t position, bigtime_t duration)
{
	if (position == fPosition && duration == fDuration)
		return;

	const bigtime_t longest = max_c(fPosition, fDuration);
	const bool newLength = duration != fDuration;
	fPosition = position;
	fDuration = duration;
	if (newLength || (position > duration
			&& time_length(position) != time_length(longest))) {
		InvalidateLayout();
	}
	_Update();
}
// SPDX-SnippetEnd


void
DurationView::SetMode(uint32 mode)
{
	if (mode == fMode)
		return;

	fMode = mode;
	_Update();
}


void
DurationView::SetSymbolScale(float scale)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BFont font(be_plain_font);
	font.SetSize(font.Size() * scale);
	SetFont(&font);
// SPDX-SnippetEnd

	InvalidateLayout();
}


void
DurationView::_Update()
{
	switch (fMode) {
		case kTimeElapsed:
			_GenerateString(fPosition);
			break;
		default:
		case kTimeToFinish:
			_GenerateString(fPosition - fDuration);
			break;
		case kDuration:
			_GenerateString(fDuration);
			break;
	}
}


void
DurationView::_GenerateString(bigtime_t duration)
{
	duration /= 1000000;
	if (fDisplayDuration == duration)
		return;

	fDisplayDuration = duration;

	char string[64];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	const bool left = duration < 0;
	duration_to_string(left ? -duration : duration, string, sizeof(string));

	BString text(string);
	if (left)
		text.Prepend(B_UTF8_MINUS);
	SetText(text);
// SPDX-SnippetEnd
}
