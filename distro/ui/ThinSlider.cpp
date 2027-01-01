/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ThinSlider.h"

#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Window.h>

#include "R5UI.h"

#include <algorithm>
#include <math.h>


namespace BAppearanceKit {


// At font size 12
static const float kHeight = 20;
static const float kThinLine = 4;
static const float kThickLine = 8;
static const float kGrip = 14;


BThinSlider::BThinSlider(const char* name, BMessage* message, int32 minValue,
	int32 maxValue)
	:
	BSlider(name, NULL, message, minValue, maxValue, B_HORIZONTAL,
		B_BLOCK_THUMB),
	fScale(1),
	fMinimumWidth(60),
	fFilled(true),
	fHover(false)
{
	std::fill(_reserved, _reserved + 8, 0);
}


BThinSlider::~BThinSlider()
{
}


void
BThinSlider::SetScale(float scale)
{
	if (scale <= 0 || scale == fScale)
		return;
	fScale = scale;
	InvalidateLayout();
	Invalidate();
}


float
BThinSlider::Scale() const
{
	return fScale;
}


void
BThinSlider::SetFilled(bool filled)
{
	if (fFilled == filled)
		return;
	fFilled = filled;
	Invalidate();
}


bool
BThinSlider::IsFilled() const
{
	return fFilled;
}


void
BThinSlider::SetMinimumWidth(float width)
{
	if (width == fMinimumWidth)
		return;
	fMinimumWidth = width;
	InvalidateLayout();
}


void
BThinSlider::Draw(BRect updateRect)
{
	(void)updateRect;
	const bool focus = IsFocus() && Window() != NULL && Window()->IsActive();
	const bool large = IsEnabled() && (fHover || IsTracking() || focus);

	BRect line = BarFrame();
	const float inset = (line.Height() + 1
		- _Pixels(large ? kThickLine : kThinLine)) / 2;
	line.InsetBy(0, floorf(inset));
	const float radius = (line.Height() + 1) / 2;

	PushState();
	const bool light = LowColor().IsLight();
	rgb_color track = light ? make_color(20, 20, 20, 46)
		: make_color(255, 255, 255, 51);
	if (!IsEnabled())
		track.alpha /= 2;
	SetHighColor(track);
	r5_fill_round_rect(this, line, radius, radius);

	const BRect thumb = ThumbFrame();
	const float center = roundf((thumb.left + thumb.right) / 2);
	if (IsEnabled() && fFilled && center > line.left + 1) {
		BRect fill(line);
		fill.right = std::min(center, line.right);
		// The first pixels are the round end of the line, not a wider dot.
		const float corner = std::min(radius, (fill.Width() + 1) / 2);
		SetHighColor(ui_color(B_STATUS_BAR_COLOR));
		r5_fill_round_rect(this, fill, corner, corner);
	}

	if (large) {
		BRect grip(thumb.InsetByCopy(1, 1));
		if (focus) {
			SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
			r5_fill_ellipse(this, grip.InsetByCopy(-1, -1));
		}
		SetHighColor(0, 0, 0, 90);
		r5_fill_ellipse(this, grip);
		SetHighColor(255, 255, 255);
		r5_fill_ellipse(this, grip.InsetByCopy(1, 1));
	}
	PopState();
}


void
BThinSlider::MouseDown(BPoint where)
{
	BSlider::MouseDown(where);
	Invalidate();
}


void
BThinSlider::MouseUp(BPoint where)
{
	BSlider::MouseUp(where);
	fHover = Bounds().Contains(where);
	Invalidate();
}


void
BThinSlider::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	const bool hover = dragMessage == NULL
		&& (transit == B_ENTERED_VIEW || transit == B_INSIDE_VIEW);
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
	BSlider::MouseMoved(where, transit, dragMessage);
}


/*!	The thick line, also while the thin one is drawn: BSlider works out the
	places with it.
*/
BRect
BThinSlider::BarFrame() const
{
	const BRect bounds(Bounds());
	const float side = ceilf(_Pixels(kGrip) / 2);
	const float height = _Pixels(kThickLine);
	const float top = floorf((bounds.Height() + 1 - height) / 2);
	return BRect(bounds.left + side, top, bounds.right - side,
		top + height - 1);
}


/*!	With a pixel around the grip for its smooth edge. */
BRect
BThinSlider::ThumbFrame() const
{
	const BRect bar = BarFrame();
	const float side = _Pixels(kGrip) + 2;
	// From the first to the last pixel, as BSlider places the mouse.
	const float x = floorf(bar.left + 1 + Position() * (bar.Width() - 2));
	const float y = (bar.top + bar.bottom + 1) / 2;
	const BPoint leftTop(x - floorf(side / 2), floorf(y - side / 2));
	return BRect(leftTop, leftTop + BPoint(side - 1, side - 1));
}


void
BThinSlider::GetPreferredSize(float* _width, float* _height)
{
	const BSize size = PreferredSize();
	if (_width != NULL)
		*_width = std::max(Bounds().Width(), size.width);
	if (_height != NULL)
		*_height = size.height;
}


BSize
BThinSlider::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(_Pixels(fMinimumWidth) - 1, _Pixels(kHeight) - 1));
}


BSize
BThinSlider::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, _Pixels(kHeight) - 1));
}


BSize
BThinSlider::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(_Pixels(std::max(fMinimumWidth, 100.0f)) - 1,
			_Pixels(kHeight) - 1));
}


float
BThinSlider::_Pixels(float size) const
{
	const float font = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	// Even, so that the line and the grip have the same middle.
	return std::max(2.0f,
		2 * roundf(size * fScale * std::max(font, 9.0f) / 24.0f));
}


void BThinSlider::_ReservedThinSlider1() {}
void BThinSlider::_ReservedThinSlider2() {}
void BThinSlider::_ReservedThinSlider3() {}
void BThinSlider::_ReservedThinSlider4() {}


}	// namespace BAppearanceKit
