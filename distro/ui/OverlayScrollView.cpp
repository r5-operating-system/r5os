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

#include "OverlayScrollView.h"

#include <Font.h>
#include <Message.h>
#include <MessageFilter.h>
#include <ScrollBar.h>
#include <Window.h>

#include <algorithm>
#include <math.h>

#include "OverlayScrollBar.h"


namespace BAppearanceKit {


// The BScrollBar the target works with. It is never shown.
class BOverlayScrollView::RangeBar : public BScrollBar {
public:
	RangeBar(BOverlayScrollView* owner, BView* scroller,
		orientation direction)
		:
		BScrollBar(direction == B_VERTICAL ? "vertical range"
			: "horizontal range", scroller, 0, 0, direction),
		fOwner(owner)
	{
	}

	virtual void ValueChanged(float newValue)
	{
		BScrollBar::ValueChanged(newValue);
		fOwner->_Scrolled(Orientation());
	}

private:
	BOverlayScrollView*	fOwner;
};


// The bar one sees. Moved by the person, it moves the range bar, which
// scrolls the target.
class BOverlayScrollView::ListBar : public BOverlayScrollBar {
public:
	ListBar(BOverlayScrollView* owner, orientation direction)
		:
		BOverlayScrollBar(owner, direction),
		fOwner(owner)
	{
	}

	virtual void ValueChanged(float newValue)
	{
		fOwner->fRanges[Orientation()]->SetValue(newValue);
	}

private:
	BOverlayScrollView*	fOwner;
};


// The mouse goes to the list, or to a view in one of its rows. The filter
// sees it first, so the list needs no code of its own for the bar.
class BOverlayScrollView::MouseFilter : public BMessageFilter {
public:
	MouseFilter(BOverlayScrollView* owner)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
		fOwner(owner)
	{
	}

	virtual filter_result Filter(BMessage* message, BHandler** target)
	{
		if (message->what != B_MOUSE_DOWN && message->what != B_MOUSE_MOVED
			&& message->what != B_MOUSE_UP
			&& message->what != B_MOUSE_WHEEL_CHANGED) {
			return B_DISPATCH_MESSAGE;
		}
		BView* view = dynamic_cast<BView*>(*target);
		if (view == NULL || !fOwner->_Holds(view))
			return B_DISPATCH_MESSAGE;
		if (message->what == B_MOUSE_WHEEL_CHANGED) {
			// With every row in view the wheel is for what is around the
			// list: a page that scrolls.
			if (!fOwner->_CanScroll() && fOwner->Parent() != NULL)
				*target = fOwner->Parent();
			return B_DISPATCH_MESSAGE;
		}
		return fOwner->_MouseEvent(message, view)
			? B_SKIP_MESSAGE : B_DISPATCH_MESSAGE;
	}

private:
	BOverlayScrollView*	fOwner;
};


BOverlayScrollView::BOverlayScrollView(const char* name, BView* target,
	uint32 flags, bool horizontal, bool vertical, border_style border)
	:
	BScrollView(name, target, flags | B_WILL_DRAW | B_FRAME_EVENTS
		| B_DRAW_ON_CHILDREN, false, false, border),
	fFilter(NULL),
	fOwnBars(false),
	fPressed(false)
{
	fRanges[0] = fRanges[1] = NULL;
	fBars[0] = fBars[1] = NULL;
	_reserved[0] = _reserved[1] = _reserved[2] = _reserved[3] = 0;

	if (target == NULL)
		return;

	// A BColumnListView brings its own bars.
	for (int32 i = 0; i < target->CountChildren(); i++) {
		BScrollBar* bar = dynamic_cast<BScrollBar*>(target->ChildAt(i));
		if (bar == NULL || bar->Target() == NULL)
			continue;
		fOwnBars = true;
		if (bar->IsHidden(bar))
			continue;
		BView* scroller = bar->Target();
		bar->SetTarget((BView*)NULL);
		bar->Hide();
		_AddRange(bar->Orientation(), scroller, bar);
	}
	if (fOwnBars) {
		target->InvalidateLayout();
		return;
	}
	if (horizontal)
		_AddRange(B_HORIZONTAL, target, NULL);
	if (vertical)
		_AddRange(B_VERTICAL, target, NULL);
}


BOverlayScrollView::~BOverlayScrollView()
{
}


BOverlayScrollBar*
BOverlayScrollView::OverlayScrollBar(orientation direction) const
{
	return fBars[direction];
}


void
BOverlayScrollView::AttachedToWindow()
{
	BScrollView::AttachedToWindow();

	for (int32 i = 0; i < 2; i++) {
		if (fRanges[i] != NULL)
			fBars[i] = new ListBar(this, (orientation)i);
	}
	// Of the window and not of the target: a row can hold views.
	fFilter = new MouseFilter(this);
	Window()->AddCommonFilter(fFilter);
}


void
BOverlayScrollView::DetachedFromWindow()
{
	Window()->RemoveCommonFilter(fFilter);
	delete fFilter;
	fFilter = NULL;
	fPressed = false;
	for (int32 i = 0; i < 2; i++) {
		delete fBars[i];
		fBars[i] = NULL;
	}

	BScrollView::DetachedFromWindow();
}


void
BOverlayScrollView::WindowActivated(bool active)
{
	BScrollView::WindowActivated(active);

	for (int32 i = 0; !active && i < 2; i++) {
		if (fBars[i] != NULL)
			fBars[i]->CancelTracking();
	}
}


void
BOverlayScrollView::FrameResized(float newWidth, float newHeight)
{
	BScrollView::FrameResized(newWidth, newHeight);
	_FixRange();
}


void
BOverlayScrollView::Draw(BRect updateRect)
{
	// Not every control look leaves the frame out for B_NO_BORDER.
	if (Border() != B_NO_BORDER)
		BScrollView::Draw(updateRect);
}


void
BOverlayScrollView::DrawAfterChildren(BRect updateRect)
{
	_Sync();
	for (int32 i = 0; i < 2; i++) {
		if (fBars[i] != NULL)
			fBars[i]->Draw(updateRect);
	}
}


void
BOverlayScrollView::DoLayout()
{
	BScrollView::DoLayout();
	_FixRange();
}


void
BOverlayScrollView::_AddRange(orientation direction, BView* scroller,
	const BScrollBar* from)
{
	RangeBar* range = new RangeBar(this, scroller, direction);
	if (from != NULL) {
		float a;
		float b;
		from->GetRange(&a, &b);
		range->SetRange(a, b);
		from->GetSteps(&a, &b);
		range->SetSteps(a, b);
		range->SetProportion(from->Proportion());
	}
	range->Hide();
	AddChild(range);
	fRanges[direction] = range;
}


// A list keeps the range of its scroll bars itself. For another view with a
// layout BScrollView does it for its own bars, which are not here.
void
BOverlayScrollView::_FixRange()
{
	BView* target = Target();
	if (target == NULL || fOwnBars
		|| (target->Flags() & B_SUPPORTS_LAYOUT) == 0
		|| (target->Flags() & B_SCROLL_VIEW_AWARE) != 0) {
		return;
	}
	BSize size = target->PreferredSize();
	for (int32 i = 0; i < 2; i++) {
		if (fRanges[i] == NULL)
			continue;
		float content = i == B_VERTICAL ? size.Height() : size.Width();
		float visible = i == B_VERTICAL ? target->Bounds().Height()
			: target->Bounds().Width();
		fRanges[i]->SetRange(0, std::max(content - visible, 0.0f));
		fRanges[i]->SetSteps(be_plain_font->Size() * 1.33f, visible);
		fRanges[i]->SetProportion(content > 0 ? visible / content : 1);
	}
}


// Where the scrolled content is, in this view's coordinates: of a
// BColumnListView the rows, without the titles.
BRect
BOverlayScrollView::_Area() const
{
	RangeBar* range = fRanges[B_VERTICAL] != NULL ? fRanges[B_VERTICAL]
		: fRanges[B_HORIZONTAL];
	BView* scroller = range != NULL ? range->Target() : NULL;
	if (scroller == NULL)
		return BRect();
	BRect area = scroller->Frame();
	for (BView* view = scroller->Parent(); view != NULL && view != this;
			view = view->Parent()) {
		view->ConvertToParent(&area);
	}
	return area;
}


// The list changes the range bars whenever it likes, and their setters are
// not virtual: the overlay bars take over what they say before each use.
void
BOverlayScrollView::_Sync()
{
	BRect area = _Area();
	bool scrolls[2] = { false, false };
	for (int32 i = 0; i < 2; i++) {
		if (fBars[i] == NULL)
			continue;
		float min;
		float max;
		float small;
		float large;
		fRanges[i]->GetRange(&min, &max);
		fRanges[i]->GetSteps(&small, &large);
		fBars[i]->SetArea(area);
		fBars[i]->SetRange(min, max);
		fBars[i]->SetSteps(small, large);
		fBars[i]->SetProportion(fRanges[i]->Proportion());
		fBars[i]->SetValue(fRanges[i]->Value());
		scrolls[i] = max > min;
	}
	if (fBars[B_VERTICAL] != NULL)
		fBars[B_VERTICAL]->SetCornerSpace(scrolls[B_HORIZONTAL]);
}


// The target scrolled. app_server moved its pixels, and with them a bar that
// was drawn on them: that part is drawn again.
void
BOverlayScrollView::_Scrolled(orientation direction)
{
	ListBar* bar = fBars[direction];
	if (bar == NULL)
		return;
	ListBar* other = fBars[direction == B_VERTICAL ? B_HORIZONTAL : B_VERTICAL];
	_Sync();
	// Along its own direction a bar stays within its frame, which Flash()
	// invalidates; the other one moved sideways.
	if (other != NULL && other->IsShown())
		Invalidate(_Area());
	bar->Flash();
}


bool
BOverlayScrollView::_Holds(BView* view) const
{
	BView* parent = view->Parent();
	while (parent != NULL && parent != this)
		parent = parent->Parent();
	return parent != NULL;
}


bool
BOverlayScrollView::_CanScroll() const
{
	for (int32 i = 0; i < 2; i++) {
		float min = 0;
		float max = 0;
		if (fRanges[i] != NULL)
			fRanges[i]->GetRange(&min, &max);
		if (max > min)
			return true;
	}
	return false;
}


// True when the event was for a bar.
bool
BOverlayScrollView::_MouseEvent(BMessage* message, BView* view)
{
	BPoint where;
	if (message->FindPoint("screen_where", &where) != B_OK)
		return false;
	ConvertFromScreen(&where);

	int32 buttons = 0;
	message->FindInt32("buttons", &buttons);

	switch (message->what) {
		case B_MOUSE_DOWN:
			if (fPressed)
				return true;
			if ((buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
				return false;
			_Sync();
			for (int32 i = 0; i < 2 && !fPressed; i++)
				fPressed = fBars[i] != NULL && fBars[i]->MouseDown(where);
			if (fPressed) {
				// The view gets the moves and the release outside it too.
				view->SetMouseEventMask(B_POINTER_EVENTS,
					B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY);
			}
			return fPressed;

		case B_MOUSE_MOVED:
		{
			// With a button down the list selects, or something is dragged
			// over it: that is not for a bar.
			if (!fPressed && buttons != 0)
				return false;
			int32 transit = B_INSIDE_VIEW;
			message->FindInt32("be:transit", &transit);
			_Sync();
			for (int32 i = 0; i < 2; i++) {
				if (fBars[i] != NULL)
					fBars[i]->MouseMoved(where, transit);
			}
			return fPressed;
		}

		case B_MOUSE_UP:
			if (!fPressed)
				return false;
			for (int32 i = 0; i < 2; i++) {
				if (fBars[i] != NULL)
					fBars[i]->MouseUp(where);
			}
			fPressed = (buttons & B_PRIMARY_MOUSE_BUTTON) != 0;
			return true;
	}
	return false;
}


void BOverlayScrollView::_ReservedOverlayScrollView1() {}
void BOverlayScrollView::_ReservedOverlayScrollView2() {}
void BOverlayScrollView::_ReservedOverlayScrollView3() {}
void BOverlayScrollView::_ReservedOverlayScrollView4() {}


}	// namespace BAppearanceKit
