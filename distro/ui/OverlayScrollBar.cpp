/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#include "OverlayScrollBar.h"

#include <Font.h>
#include <Looper.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <View.h>

#include <algorithm>
#include <math.h>
#include <new>

#include "R5UI.h"


namespace BAppearanceKit {


static const uint32 kFadeTick = 'oSbT';

// The owner's decisions of 13 Dec 2026 (#5428), at the 12 point design
// size; every length follows the plain font.
static const float kThinWidth = 6;
static const float kWideWidth = 10;
static const float kTrackWidth = 14;
static const float kEdgeGap = 2;
static const float kMinKnobLength = 24;
static const bigtime_t kFadeIn = 120000;
static const bigtime_t kFadeDelay = 800000;
static const bigtime_t kFadeOut = 300000;
static const bigtime_t kFrame = 16000;

static const rgb_color kInk = { 15, 23, 42, 255 };
static const rgb_color kWhite = { 255, 255, 255, 255 };
static const rgb_color kBlack = { 0, 0, 0, 255 };
static const rgb_color kLightTrack = { 240, 242, 245, 255 };
static const rgb_color kDarkTrack = { 32, 35, 42, 255 };


static rgb_color
with_alpha(rgb_color color, float alpha)
{
	if (alpha < 0)
		alpha = 0;
	if (alpha > 1)
		alpha = 1;
	color.alpha = (uint8)roundf(alpha * 255);
	return color;
}


BOverlayScrollBar::BOverlayScrollBar(BView* target, orientation direction)
	:
	BHandler(direction == B_VERTICAL ? "vertical overlay scroll bar"
		: "horizontal overlay scroll bar"),
	fTarget(target),
	fOrientation(direction),
	fValue(0),
	fMin(0),
	fMax(0),
	fProportion(1),
	fSmallStep(1),
	fLargeStep(10),
	fCornerSpace(false),
	fHover(false),
	fTracking(false),
	fGrabOffset(0),
	fShownSince(0),
	fLastActivity(0),
	fRunner(NULL)
{
}


BOverlayScrollBar::~BOverlayScrollBar()
{
	delete fRunner;
	if (Looper() != NULL)
		Looper()->RemoveHandler(this);
}


BView*
BOverlayScrollBar::Target() const
{
	return fTarget;
}


orientation
BOverlayScrollBar::Orientation() const
{
	return fOrientation;
}


void
BOverlayScrollBar::SetValue(float value)
{
	if (fTracking)
		return;
	if (value < fMin)
		value = fMin;
	if (value > fMax)
		value = fMax;
	if (value == fValue)
		return;
	fValue = value;
	_Invalidate();
}


float
BOverlayScrollBar::Value() const
{
	return fValue;
}


void
BOverlayScrollBar::SetRange(float min, float max)
{
	if (max < min)
		max = min;
	if (min == fMin && max == fMax)
		return;
	fMin = min;
	fMax = max;
	if (fValue < fMin)
		fValue = fMin;
	if (fValue > fMax)
		fValue = fMax;
	// Nothing left to scroll: a drag cannot go on.
	if (fMax <= fMin)
		CancelTracking();
	_Invalidate();
}


void
BOverlayScrollBar::GetRange(float* min, float* max) const
{
	if (min != NULL)
		*min = fMin;
	if (max != NULL)
		*max = fMax;
}


void
BOverlayScrollBar::SetProportion(float proportion)
{
	if (proportion < 0)
		proportion = 0;
	if (proportion > 1)
		proportion = 1;
	if (proportion == fProportion)
		return;
	fProportion = proportion;
	_Invalidate();
}


float
BOverlayScrollBar::Proportion() const
{
	return fProportion;
}


void
BOverlayScrollBar::SetSteps(float smallStep, float largeStep)
{
	fSmallStep = smallStep;
	fLargeStep = largeStep;
}


void
BOverlayScrollBar::GetSteps(float* smallStep, float* largeStep) const
{
	if (smallStep != NULL)
		*smallStep = fSmallStep;
	if (largeStep != NULL)
		*largeStep = fLargeStep;
}


void
BOverlayScrollBar::SetCornerSpace(bool space)
{
	if (space == fCornerSpace)
		return;
	_Invalidate();
	fCornerSpace = space;
	_Invalidate();
}


bool
BOverlayScrollBar::CornerSpace() const
{
	return fCornerSpace;
}


void
BOverlayScrollBar::Flash()
{
	if (fMax <= fMin)
		return;
	bigtime_t now = system_time();
	if (_Opacity(now) <= 0)
		fShownSince = now;
	fLastActivity = now;
	_Invalidate();
	_Schedule();
}


bool
BOverlayScrollBar::IsShown() const
{
	return fMax > fMin && _Opacity(system_time()) > 0;
}


bool
BOverlayScrollBar::IsTracking() const
{
	return fTracking;
}


void
BOverlayScrollBar::CancelTracking()
{
	if (!fTracking && !fHover)
		return;
	fTracking = false;
	fHover = false;
	fLastActivity = system_time();
	_Invalidate();
	_Schedule();
}


BRect
BOverlayScrollBar::Frame() const
{
	if (fTarget == NULL)
		return BRect();
	float s = _Scale();
	float track = ceilf(kTrackWidth * s);
	float gap = ceilf(kEdgeGap * s);
	BRect bounds = fArea.IsValid() ? fArea : fTarget->Bounds();
	float corner = fCornerSpace ? track : 0;
	if (fOrientation == B_VERTICAL) {
		return BRect(bounds.right - track + 1, bounds.top + gap, bounds.right,
			bounds.bottom - gap - corner);
	}
	return BRect(bounds.left + gap, bounds.bottom - track + 1,
		bounds.right - gap - corner, bounds.bottom);
}


void
BOverlayScrollBar::SetArea(BRect area)
{
	if (area == fArea)
		return;
	_Invalidate();
	fArea = area;
	_Invalidate();
}


BRect
BOverlayScrollBar::Area() const
{
	return fArea;
}


void
BOverlayScrollBar::Draw(BRect updateRect)
{
	if (fTarget == NULL || fMax <= fMin)
		return;
	BRect frame = Frame();
	if (!frame.IsValid() || !frame.Intersects(updateRect))
		return;
	float opacity = _Opacity(system_time());
	if (opacity <= 0)
		return;

	bool wide = fHover || fTracking;
	bool dark = !ui_color(B_PANEL_BACKGROUND_COLOR).IsLight();

	fTarget->PushState();
	fTarget->SetDrawingMode(B_OP_ALPHA);
	fTarget->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	fTarget->SetPenSize(1);

	if (wide) {
		// A soft tint under the wide bar, without blur (owner, 13 Dec
		// 2026): the same with and without the GPU.
		float r = floorf(frame.Width() < frame.Height()
			? (frame.Width() + 1) / 2 : (frame.Height() + 1) / 2);
		fTarget->SetHighColor(with_alpha(dark ? kDarkTrack : kLightTrack,
			(dark ? 0.90f : 0.88f) * opacity));
		r5_fill_round_rect(fTarget, frame, r, r);
		fTarget->SetHighColor(with_alpha(dark ? kWhite : kInk,
			0.12f * opacity));
		if (fOrientation == B_VERTICAL)
			fTarget->StrokeLine(frame.LeftTop(), frame.LeftBottom());
		else
			fTarget->StrokeLine(frame.LeftTop(), frame.RightTop());
	}

	BRect knob = _KnobFrame(wide);
	float radius = floorf(fOrientation == B_VERTICAL
		? (knob.Width() + 1) / 2 : (knob.Height() + 1) / 2);
	float strength = fTracking ? (dark ? 0.78f : 0.72f)
		: wide ? (dark ? 0.65f : 0.60f) : (dark ? 0.50f : 0.45f);
	fTarget->SetHighColor(with_alpha(dark ? kWhite : kInk,
		strength * opacity));
	r5_fill_round_rect(fTarget, knob, radius, radius);
	// The 1 pixel edge in the other colour keeps the knob visible on a
	// page of its own colour.
	BRect edge = knob.InsetByCopy(-1, -1);
	fTarget->SetHighColor(with_alpha(dark ? kBlack : kWhite,
		(dark ? 0.45f : 0.55f) * opacity));
	fTarget->StrokeRoundRect(edge, radius + 1, radius + 1);

	fTarget->PopState();
}


bool
BOverlayScrollBar::MouseDown(BPoint where)
{
	if (fTarget == NULL || fMax <= fMin || !Frame().Contains(where))
		return false;
	BRect knob = _KnobFrame(true);
	bool vertical = fOrientation == B_VERTICAL;
	float at = vertical ? where.y : where.x;
	float start = vertical ? knob.top : knob.left;
	float end = vertical ? knob.bottom : knob.right;
	fHover = true;
	if (at >= start && at <= end) {
		fTracking = true;
		fGrabOffset = at - start;
	} else if ((modifiers() & B_SHIFT_KEY) != 0) {
		// Shift and a click: the knob's middle jumps to the pointer.
		BRect frame = Frame();
		float length = end - start + 1;
		float trackStart = vertical ? frame.top : frame.left;
		float trackLength = (vertical ? frame.Height() : frame.Width()) + 1
			- length;
		float position = at - length / 2 - trackStart;
		_SetValueFromPerson(trackLength > 0
			? fMin + (fMax - fMin) * position / trackLength : fMin);
		// The knob is now under the pointer: drag on from here.
		fTracking = true;
		fGrabOffset = length / 2;
	} else
		_SetValueFromPerson(fValue + (at < start ? -fLargeStep : fLargeStep));
	fLastActivity = system_time();
	_Invalidate();
	_Schedule();
	return true;
}


bool
BOverlayScrollBar::MouseMoved(BPoint where, uint32 transit)
{
	if (fTarget == NULL)
		return false;
	if (fTracking) {
		BRect frame = Frame();
		BRect knob = _KnobFrame(true);
		bool vertical = fOrientation == B_VERTICAL;
		float length = (vertical ? knob.Height() : knob.Width()) + 1;
		float trackStart = vertical ? frame.top : frame.left;
		float trackLength = (vertical ? frame.Height() : frame.Width()) + 1
			- length;
		float position = (vertical ? where.y : where.x) - fGrabOffset
			- trackStart;
		if (trackLength > 0)
			_SetValueFromPerson(fMin + (fMax - fMin) * position / trackLength);
		fLastActivity = system_time();
		return true;
	}
	bool inside = fMax > fMin && transit != B_EXITED_VIEW
		&& transit != B_OUTSIDE_VIEW && Frame().Contains(where);
	if (inside != fHover) {
		bigtime_t now = system_time();
		if (inside && _Opacity(now) <= 0)
			fShownSince = now;
		fHover = inside;
		fLastActivity = now;
		_Invalidate();
		_Schedule();
	}
	return inside;
}


bool
BOverlayScrollBar::MouseUp(BPoint where)
{
	if (!fTracking)
		return false;
	fTracking = false;
	fHover = fTarget != NULL && Frame().Contains(where);
	fLastActivity = system_time();
	_Invalidate();
	_Schedule();
	return true;
}


void
BOverlayScrollBar::ValueChanged(float newValue)
{
	(void)newValue;
}


void
BOverlayScrollBar::MessageReceived(BMessage* message)
{
	if (message->what != kFadeTick) {
		BHandler::MessageReceived(message);
		return;
	}
	_Invalidate();
	_Schedule();
}


float
BOverlayScrollBar::_Scale() const
{
	float size = be_plain_font->Size();
	return size > 0 ? size / 12.0f : 1.0f;
}


float
BOverlayScrollBar::_Opacity(bigtime_t now) const
{
	if (fHover || fTracking)
		return 1;
	if (fLastActivity == 0)
		return 0;
	bigtime_t since = now - fLastActivity;
	float opacity = 1;
	if (since >= kFadeDelay + kFadeOut)
		return 0;
	if (since > kFadeDelay)
		opacity = 1 - (float)(since - kFadeDelay) / kFadeOut;
	bigtime_t shown = now - fShownSince;
	if (shown >= 0 && shown < kFadeIn)
		opacity = std::min(opacity, (float)shown / kFadeIn);
	return opacity;
}


BRect
BOverlayScrollBar::_KnobFrame(bool wide) const
{
	BRect frame = Frame();
	float s = _Scale();
	float width = roundf((wide ? kWideWidth : kThinWidth) * s);
	float gap = roundf(kEdgeGap * s);
	bool vertical = fOrientation == B_VERTICAL;
	float trackLength = (vertical ? frame.Height() : frame.Width()) + 1;
	float length = std::max(roundf(kMinKnobLength * s),
		roundf(trackLength * fProportion));
	if (length > trackLength)
		length = trackLength;
	float position = fMax > fMin
		? (trackLength - length) * (fValue - fMin) / (fMax - fMin) : 0;
	if (vertical) {
		float right = frame.right - gap;
		float top = roundf(frame.top + position);
		return BRect(right - width + 1, top, right, top + length - 1);
	}
	float bottom = frame.bottom - gap;
	float left = roundf(frame.left + position);
	return BRect(left, bottom - width + 1, left + length - 1, bottom);
}


void
BOverlayScrollBar::_SetValueFromPerson(float value)
{
	if (value < fMin)
		value = fMin;
	if (value > fMax)
		value = fMax;
	value = roundf(value);
	if (value == fValue)
		return;
	fValue = value;
	_Invalidate();
	ValueChanged(fValue);
}


// The next tick of the fade: every frame while it fades in or out, once at
// the start of the fade out, none while it is held or gone.
void
BOverlayScrollBar::_Schedule()
{
	delete fRunner;
	fRunner = NULL;
	if (fTarget == NULL || fHover || fTracking || fLastActivity == 0)
		return;
	if (Looper() == NULL) {
		BLooper* looper = fTarget->Looper();
		if (looper == NULL)
			return;
		looper->AddHandler(this);
	}
	bigtime_t now = system_time();
	bigtime_t since = now - fLastActivity;
	bigtime_t shown = now - fShownSince;
	bigtime_t delay;
	if (since >= kFadeDelay + kFadeOut)
		return;
	if (since >= kFadeDelay || (shown >= 0 && shown < kFadeIn))
		delay = kFrame;
	else
		delay = kFadeDelay - since;
	BMessage tick(kFadeTick);
	fRunner = new(std::nothrow) BMessageRunner(BMessenger(this), &tick,
		delay, 1);
}


void
BOverlayScrollBar::_Invalidate()
{
	if (fTarget != NULL && fTarget->Window() != NULL)
		fTarget->Invalidate(Frame().InsetByCopy(-1, -1));
}


void BOverlayScrollBar::_ReservedOverlayScrollBar1() {}
void BOverlayScrollBar::_ReservedOverlayScrollBar2() {}
void BOverlayScrollBar::_ReservedOverlayScrollBar3() {}
void BOverlayScrollBar::_ReservedOverlayScrollBar4() {}


}	// namespace BAppearanceKit
