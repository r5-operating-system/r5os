/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2000, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered trademarks
of Be Incorporated in the United States and other countries. Other brand product
names are registered trademarks or trademarks of their respective holders.
All rights reserved.
*/

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



//	ListView title drawing and mouse manipulation classes


#include "TitleView.h"

#include <Alert.h>
#include <Application.h>
#include <ControlLook.h>
#include <Debug.h>
#include <PopUpMenu.h>
#include <Window.h>

#include <algorithm>

#include <stdio.h>
#include <string.h>

#include "Commands.h"
#include "ContainerWindow.h"
#include "PoseView.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "TrackerLook.h"
// SPDX-SnippetEnd
#include "Utilities.h"


#define APP_SERVER_CLEARS_BACKGROUND 1


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const float kMinFontSize = 8.0f;
static const float kTriangleSpace = 14.0f;
	// after a title that sorts: 6, and the triangle


static rgb_color
_WithAlpha(rgb_color color, uint8 alpha)
{
	color.alpha = alpha;
	return color;
}
// SPDX-SnippetEnd


//	#pragma mark - BTitleView


BTitleView::BTitleView(BPoseView* view)
	:
	BView("TitleView", B_WILL_DRAW),
	fPoseView(view),
	fTitleList(10),
	fHorizontalResizeCursor(B_CURSOR_ID_RESIZE_EAST_WEST),
	fPreviouslyClickedColumnTitle(0),
	fPreviousLeftClickTime(0),
	fTrackingState(NULL)
{
	SetHighUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
#if APP_SERVER_CLEARS_BACKGROUND
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
#else
	SetViewColor(B_TRANSPARENT_COLOR);
#endif

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fPressedTitle = NULL;
	fHoverTitle = NULL;
	fHover = false;
	fGlass = false;
	_FollowPlainFont();
// SPDX-SnippetEnd

	Reset();
}


BTitleView::~BTitleView()
{
	delete fTrackingState;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The titles are smaller than the plain font, in a row of a fixed height.
void
BTitleView::_FollowPlainFont()
{
	const float size
		= std::max(kMinFontSize, tracker_px(kTrackerSmallText));
	BFont titleFont(be_plain_font);
	titleFont.SetSize(size);
	SetFont(&titleFont);
	font_height height;
	titleFont.GetHeight(&height);
	fPreferredHeight = std::max(tracker_px(kTrackerHeadingHeight) - 1,
		ceilf(height.ascent + height.descent) + 2);
}


void
BTitleView::SetTracking(const BColumnTitle* pressed, BRect outline)
{
	if (fPressedTitle == pressed && fOutline == outline)
		return;
	fPressedTitle = pressed;
	fOutline = outline;
	Invalidate();
}


void
BTitleView::SetGlass(bool glass)
{
	if (fGlass == glass)
		return;
	fGlass = glass;
	Invalidate();
}


bool
BTitleView::IsFirst(const BColumnTitle* title) const
{
	// by the columns: the titles are not in their order after a move
	return title->Column() == fPoseView->FirstColumn();
}


void
BTitleView::_SetHover(bool hover, const BColumnTitle* title)
{
	if (fHover == hover && fHoverTitle == title)
		return;
	fHover = hover;
	fHoverTitle = title;
	Invalidate();
}


void
BTitleView::MessageReceived(BMessage* message)
{
	if (message->what == B_FONTS_UPDATED) {
		_FollowPlainFont();
		InvalidateLayout();
		Invalidate();
	}
	_inherited::MessageReceived(message);
}
// SPDX-SnippetEnd


void
BTitleView::Reset()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fPressedTitle = NULL;
	fHoverTitle = NULL;
// SPDX-SnippetEnd
	fTitleList.MakeEmpty();

	for (int32 index = 0; ; index++) {
		BColumn* column = fPoseView->ColumnAt(index);
		if (!column)
			break;
		fTitleList.AddItem(new BColumnTitle(this, column));
	}
	Invalidate();
}


void
BTitleView::AddTitle(BColumn* column, const BColumn* after)
{
	int32 count = fTitleList.CountItems();
	int32 index;
	if (after) {
		for (index = 0; index < count; index++) {
			BColumn* titleColumn = fTitleList.ItemAt(index)->Column();

			if (after == titleColumn) {
				index++;
				break;
			}
		}
	} else
		index = count;

	fTitleList.AddItem(new BColumnTitle(this, column), index);
	Invalidate();
}


void
BTitleView::RemoveTitle(BColumn* column)
{
	int32 count = fTitleList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BColumnTitle* title = fTitleList.ItemAt(index);
		if (title->Column() == column) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// the list deletes it
			if (fPressedTitle == title)
				fPressedTitle = NULL;
			if (fHoverTitle == title)
				fHoverTitle = NULL;
			if (fPreviouslyClickedColumnTitle == title)
				fPreviouslyClickedColumnTitle = NULL;
// SPDX-SnippetEnd
			fTitleList.RemoveItem(title);
			break;
		}
	}

	Invalidate();
}


BSize
BTitleView::MinSize()
{
	return BSize(16, fPreferredHeight);
}


BSize
BTitleView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, fPreferredHeight);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Quiet headings: the panel, or glass, with the titles and one line under
	them. The line above belongs to what is above. Everything is drawn with
	alpha, because on glass the rest of the view is transparent.
*/
void
BTitleView::Draw(BRect updateRect)
{
	const BRect bounds(Bounds());

	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	const int32 count = fTitleList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BColumnTitle* title = fTitleList.ItemAt(index);
		if (title->Bounds().Intersects(updateRect))
			title->Draw(this, title == fPressedTitle, title == fHoverTitle);
	}

	SetHighColor(tracker_line_color());
	StrokeLine(bounds.LeftBottom(), bounds.RightBottom());

	if (fOutline.IsValid()) {
		BRect outline(fOutline);
		outline.bottom--;
		SetHighColor(_WithAlpha(ui_color(B_CONTROL_HIGHLIGHT_COLOR), 255));
		StrokeRect(outline);
	}
	SetDrawingMode(B_OP_COPY);
}
// SPDX-SnippetEnd


void
BTitleView::MouseDown(BPoint where)
{
	BContainerWindow* window = dynamic_cast<BContainerWindow*>(Window());
	if (window == NULL)
		return;

	if (!window->IsActive()) {
		// window wasn't active, activate it and bail
		window->Activate();
		return;
	}

	// finish any pending edits
	fPoseView->CommitActivePose();

	BColumnTitle* title = FindColumnTitle(where);
	BColumnTitle* resizedTitle = InColumnResizeArea(where);

	uint32 buttons;
	GetMouse(&where, &buttons);

	// Check if the user clicked the secondary mouse button.
	// if so, display the attribute menu:

	if (SecondaryMouseButtonDown(modifiers(), buttons)) {
		BPopUpMenu* menu = new BPopUpMenu("Attributes", false, false);
		window->NewAttributesMenu(menu);
		window->AddMimeTypesToMenu(menu);
		window->MarkAttributesMenu(menu);
		menu->SetTargetForItems(window->PoseView());
		menu->Go(ConvertToScreen(where), true, false);
		return;
	}

	bigtime_t doubleClickSpeed;
	get_click_speed(&doubleClickSpeed);

	if (resizedTitle) {
		bool force = static_cast<bool>(buttons & B_TERTIARY_MOUSE_BUTTON);
		if (force || (buttons & B_PRIMARY_MOUSE_BUTTON) != 0) {
			if (force || fPreviouslyClickedColumnTitle != 0) {
				if (force || system_time() - fPreviousLeftClickTime < doubleClickSpeed) {
					if (fPoseView->ResizeColumnToWidest(resizedTitle->Column())) {
						Invalidate();
						return;
					}
				}
			}
			fPreviousLeftClickTime = system_time();
			fPreviouslyClickedColumnTitle = resizedTitle;
		}
	} else if (!title)
		return;

	SetMouseEventMask(B_POINTER_EVENTS, B_NO_POINTER_HISTORY | B_LOCK_WINDOW_FOCUS);

	// track the mouse
	if (resizedTitle) {
		fTrackingState = new ColumnResizeState(this, resizedTitle, where,
			system_time() + doubleClickSpeed);
	} else {
		fTrackingState = new ColumnDragState(this, title, where,
			system_time() + doubleClickSpeed);
	}
}


void
BTitleView::MouseUp(BPoint where)
{
	if (fTrackingState == NULL)
		return;

	fTrackingState->MouseUp(where);

	delete fTrackingState;
	fTrackingState = NULL;
}


void
BTitleView::MouseMoved(BPoint where, uint32 code, const BMessage* dragMessage)
{
	BContainerWindow* window = dynamic_cast<BContainerWindow*>(Window());
	if (window == NULL)
		return;

	if (fTrackingState != NULL) {
		int32 buttons = 0;
		if (Looper() != NULL && Looper()->CurrentMessage() != NULL)
			Looper()->CurrentMessage()->FindInt32("buttons", &buttons);
		fTrackingState->MouseMoved(where, buttons);
		return;
	}

	switch (code) {
		default:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// nothing to press in a window that is not in front
			_SetHover(window->IsActive() && dragMessage == NULL,
				FindColumnTitle(where));
// SPDX-SnippetEnd
			if (InColumnResizeArea(where) && window->IsActive())
				SetViewCursor(&fHorizontalResizeCursor);
			else
				SetViewCursor(B_CURSOR_SYSTEM_DEFAULT);
			break;

		case B_EXITED_VIEW:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			_SetHover(false, NULL);
// SPDX-SnippetEnd
			SetViewCursor(B_CURSOR_SYSTEM_DEFAULT);
			break;
	}

	_inherited::MouseMoved(where, code, dragMessage);
}


BColumnTitle*
BTitleView::InColumnResizeArea(BPoint where) const
{
	int32 count = fTitleList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BColumnTitle* title = fTitleList.ItemAt(index);
		if (title->InColumnResizeArea(where))
			return title;
	}

	return NULL;
}


BColumnTitle*
BTitleView::FindColumnTitle(BPoint where) const
{
	int32 count = fTitleList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BColumnTitle* title = fTitleList.ItemAt(index);
		if (title->Bounds().Contains(where))
			return title;
	}

	return NULL;
}


BColumnTitle*
BTitleView::FindColumnTitle(const BColumn* column) const
{
	int32 count = fTitleList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BColumnTitle* title = fTitleList.ItemAt(index);
		if (title->Column() == column)
			return title;
	}

	return NULL;
}


//	#pragma mark - BColumnTitle


BColumnTitle::BColumnTitle(BTitleView* view, BColumn* column)
	:
	fColumn(column),
	fParent(view)
{
}


bool
BColumnTitle::InColumnResizeArea(BPoint where) const
{
	BRect edge(Bounds());
	edge.left = edge.right - kEdgeSize;
	edge.right += kEdgeSize;

	return edge.Contains(where);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BRect
BColumnTitle::Bounds() const
{
	// Half of the space between two columns on each side; the first title
	// starts at the edge, over the icons.
	const float margin = tracker_column_margin();
	BRect bounds(fColumn->Offset() - margin, 0, 0, fParent->Bounds().Height());
	bounds.right = fColumn->Offset() + fColumn->Width() + margin;
	if (fParent->IsFirst(this))
		bounds.left = 0;

	return bounds;
}


void
BColumnTitle::Draw(BView* view, bool pressed, bool hovered)
{
	const BRect bounds(Bounds());
	const rgb_color text = ui_color(B_PANEL_TEXT_COLOR);

	if (pressed || hovered) {
		// a light plate; the line under the titles stays free
		BRect plate(bounds);
		plate.right--;
		plate.bottom--;
		view->SetHighColor(_WithAlpha(text, pressed ? 36 : 18));
		view->FillRect(plate);
	}

	BPoseView* poseView = fParent->PoseView();
	const bool secondary = fColumn->AttrHash() == poseView->SecondarySort();
	const bool sorts = secondary
		|| fColumn->AttrHash() == poseView->PrimarySort();

	// The title starts and ends where the text of its rows does. The first
	// one starts over the icons.
	const float left = fParent->IsFirst(this)
		? poseView->ListOffset() : fColumn->Offset();
	const float right = fColumn->Offset() + fColumn->Width();
	const float triangleSpace = sorts ? tracker_px(kTriangleSpace) : 0;

	BString titleString(fColumn->Title());
	view->TruncateString(&titleString, B_TRUNCATE_END,
		std::max(right - left - triangleSpace, 0.0f));
	const float width = ceilf(view->StringWidth(titleString.String()));

	font_height fontHeight;
	view->GetFontHeight(&fontHeight);
	BPoint location(left, floorf((bounds.Height()
		+ fontHeight.ascent - fontHeight.descent) / 2));
	switch (fColumn->Alignment()) {
		case B_ALIGN_CENTER:
			location.x = floorf(left
				+ (right - left - width - triangleSpace) / 2);
			break;

		case B_ALIGN_RIGHT:
			location.x = right - width - triangleSpace;
			break;

		default:
			break;
	}

	// opaque: where the parts of a letter overlap a translucent color shows
	// darker specks
	const rgb_color ink = pressed ? _WithAlpha(text, 255)
		: tracker_panel_text_color(fParent->IsOnGlass());
	view->SetHighColor(ink);
	view->DrawString(titleString.String(), location);

	if (sorts) {
		// the way it sorts, after the title; the second column that sorts
		// is lighter
		const bool reverse = secondary
			? poseView->ReverseSecondarySort() : poseView->ReverseSort();
		const float half = tracker_px(8) / 2;
		const float height = half / 2;
		const BPoint center(location.x + width + tracker_px(6) + half,
			floorf(bounds.Height() / 2));
		const float side = reverse ? height : -height;

		const uint32 flags = view->Flags();
		view->SetFlags(flags | B_SUBPIXEL_PRECISE);
		view->SetHighColor(_WithAlpha(text, secondary ? 110 : 255));
		view->FillTriangle(center + BPoint(-half, side),
			center + BPoint(half, side), center + BPoint(0, -side));
		view->SetFlags(flags);
	}

	if (fParent->IsHovered()) {
		// where the column ends, and can be dragged
		view->SetHighColor(_WithAlpha(text, 76));
		view->StrokeLine(BPoint(bounds.right, tracker_px(4)),
			BPoint(bounds.right, bounds.bottom - 1 - tracker_px(4)));
	}
}
// SPDX-SnippetEnd


//	#pragma mark - ColumnTrackState


ColumnTrackState::ColumnTrackState(BTitleView* view, BColumnTitle* title,
	BPoint where, bigtime_t pastClickTime)
	:
	fTitleView(view),
	fTitle(title),
	fFirstClickPoint(where),
	fPastClickTime(pastClickTime),
	fHasMoved(false)
{
}


void
ColumnTrackState::MouseUp(BPoint where)
{
	// if it is pressed shortly and not moved, it is a click
	// else it is a track
	if (system_time() <= fPastClickTime && !fHasMoved)
		Clicked(where);
	else
		Done(where);
}


void
ColumnTrackState::MouseMoved(BPoint where, uint32 buttons)
{
	if (!fHasMoved && system_time() < fPastClickTime) {
		BRect moveMargin(fFirstClickPoint, fFirstClickPoint);
		moveMargin.InsetBy(-1, -1);

		if (moveMargin.Contains(where))
			return;
	}

	Moved(where, buttons);
	fHasMoved = true;
}


//	#pragma mark - ColumnResizeState


ColumnResizeState::ColumnResizeState(BTitleView* view, BColumnTitle* title,
		BPoint where, bigtime_t pastClickTime)
	:
	ColumnTrackState(view, title, where, pastClickTime),
	fInitialTrackOffset((title->fColumn->Offset() + title->fColumn->Width())
		- where.x)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	view->PoseView()->SetColumnLine(title->Bounds().right);
// SPDX-SnippetEnd
}


bool
ColumnResizeState::ValueChanged(BPoint where)
{
	float newWidth = where.x + fInitialTrackOffset
		- fTitle->fColumn->Offset();
	if (newWidth < kMinColumnWidth)
		newWidth = kMinColumnWidth;

	return newWidth != fTitle->fColumn->Width();
}


void
ColumnResizeState::Moved(BPoint where, uint32)
{
	float newWidth = where.x + fInitialTrackOffset
		- fTitle->fColumn->Offset();
	if (newWidth < kMinColumnWidth)
		newWidth = kMinColumnWidth;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The Name column gives up following the window from here on: this is a
	// width the person sets. The rest is drawn by the update that follows.
	BPoseView* poseView = fTitleView->PoseView();
	poseView->ResizeColumn(fTitle->fColumn, newWidth);
	poseView->SetColumnLine(fTitle->Bounds().right);
// SPDX-SnippetEnd
}


void
ColumnResizeState::Done(BPoint /*where*/)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fTitleView->PoseView()->ClearColumnLine();
	fTitleView->PoseView()->UpdateScrollRange();
// SPDX-SnippetEnd
}


void
ColumnResizeState::Clicked(BPoint /*where*/)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fTitleView->PoseView()->ClearColumnLine();
// SPDX-SnippetEnd
}


//	#pragma mark - ColumnDragState


ColumnDragState::ColumnDragState(BTitleView* view, BColumnTitle* columnTitle,
	BPoint where, bigtime_t pastClickTime)
	:
	ColumnTrackState(view, columnTitle, where, pastClickTime),
	fInitialMouseTrackOffset(where.x),
	fTrackingRemovedColumn(false)
{
	ASSERT(columnTitle);
	ASSERT(fTitle);
	ASSERT(fTitle->Column());
	DrawPressNoOutline();
}


// ToDo:
// Autoscroll when dragging column left/right
// fix dragging back a column before the first column (now adds as last)
// make column swaps/adds not invalidate/redraw columns to the left
void
ColumnDragState::Moved(BPoint where, uint32)
{
	// figure out where we are with the mouse
	BRect titleBounds(fTitleView->Bounds());
	bool overTitleView = titleBounds.Contains(where);
	BColumnTitle* overTitle = overTitleView ? fTitleView->FindColumnTitle(where) : 0;
	BRect titleBoundsWithMargin(titleBounds);
	titleBoundsWithMargin.InsetBy(0, -kRemoveTitleMargin);
	bool inMarginRect = overTitleView || titleBoundsWithMargin.Contains(where);

	bool drawOutline = false;
	bool undrawOutline = false;

	if (fTrackingRemovedColumn) {
		if (overTitleView) {
			// tracked back with a removed title into the title bar, add it
			// back
			fTitleView->EndRectTracking();
			fColumnArchive.Seek(0, SEEK_SET);
			BColumn* column = BColumn::InstantiateFromStream(&fColumnArchive);
			ASSERT(column);
			const BColumn* after = NULL;
			if (overTitle)
				after = overTitle->Column();

			fTitleView->PoseView()->AddColumn(column, after);
			fTrackingRemovedColumn = false;
			fTitle = fTitleView->FindColumnTitle(column);
			fInitialMouseTrackOffset += fTitle->Bounds().left;
			drawOutline = true;
		}
	} else {
		if (!inMarginRect) {
			// dragged a title out of the hysteresis margin around the
			// title bar - remove it and start dragging it as a dotted outline

			BRect rect(fTitle->Bounds());
			rect.OffsetBy(where.x - fInitialMouseTrackOffset, where.y - 5);
			fColumnArchive.Seek(0, SEEK_SET);
			fTitle->Column()->ArchiveToStream(&fColumnArchive);
			fInitialMouseTrackOffset -= fTitle->Bounds().left;
			if (fTitleView->PoseView()->RemoveColumn(fTitle->Column(), false)) {
				fTitle = 0;
				fTitleView->BeginRectTracking(rect);
				fTrackingRemovedColumn = true;
				undrawOutline = true;
			}
		} else if (overTitle && overTitle != fTitle
				// over a different column
			&& (overTitle->Bounds().left >= fTitle->Bounds().right
					// over the one to the right
				|| where.x < overTitle->Bounds().left + fTitle->Bounds().Width())) {
					// over the one to the left, far enough to not snap
					// right back
			BColumn* column = fTitle->Column();
			fInitialMouseTrackOffset -= fTitle->Bounds().left;
			// swap the columns
			fTitleView->PoseView()->MoveColumnTo(column, overTitle->Column());
			// re-grab the title object looking it up by the column
			fTitle = fTitleView->FindColumnTitle(column);
			// recalc initialMouseTrackOffset
			fInitialMouseTrackOffset += fTitle->Bounds().left;
			drawOutline = true;
		} else
			drawOutline = true;
	}

	if (drawOutline)
		DrawOutline(where.x - fInitialMouseTrackOffset);
	else if (undrawOutline)
		UndrawOutline();
}


void
ColumnDragState::Done(BPoint /*where*/)
{
	if (fTrackingRemovedColumn)
		fTitleView->EndRectTracking();
	UndrawOutline();
}


void
ColumnDragState::Clicked(BPoint /*where*/)
{
	BPoseView* poseView = fTitleView->PoseView();
	uint32 hash = fTitle->Column()->AttrHash();
	uint32 primarySort = poseView->PrimarySort();
	uint32 secondarySort = poseView->SecondarySort();
	bool shift = (modifiers() & B_SHIFT_KEY) != 0;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Shift-click on the secondary column cycles ascending, descending,
	// then off. A plain click clears the secondary sort (Haiku #14900).
	// The secondary reverse flag is not written into the view-state
	// attribute, so it lasts for this open window only.
// SPDX-SnippetEnd
	if (hash == primarySort) {
		if (shift && secondarySort) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			bool primaryReverse = poseView->ReverseSort();
			bool secondaryReverse = poseView->ReverseSecondarySort();
// SPDX-SnippetEnd
			poseView->SetPrimarySort(secondarySort);
			poseView->SetSecondarySort(primarySort);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			poseView->SetReverseSort(secondaryReverse);
			poseView->SetReverseSecondarySort(primaryReverse);
		} else {
// SPDX-SnippetEnd
			poseView->SetReverseSort(!poseView->ReverseSort());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			poseView->SetSecondarySort(0);
			poseView->SetReverseSecondarySort(false);
		}
// SPDX-SnippetEnd
	} else if (shift) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (hash == secondarySort) {
			if (!poseView->ReverseSecondarySort())
				poseView->SetReverseSecondarySort(true);
			else {
				poseView->SetSecondarySort(0);
				poseView->SetReverseSecondarySort(false);
			}
		} else {
// SPDX-SnippetEnd
			poseView->SetSecondarySort(hash);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			poseView->SetReverseSecondarySort(false);
		}
// SPDX-SnippetEnd
	} else {
		poseView->SetPrimarySort(hash);
		poseView->SetReverseSort(false);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// R5OS removed the Haiku lines that were here.
// SPDX-SnippetEnd
		poseView->SetSecondarySort(0);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		poseView->SetReverseSecondarySort(false);
	}

	if (poseView->PrimarySort() == poseView->SecondarySort()) {
		poseView->SetSecondarySort(0);
		poseView->SetReverseSecondarySort(false);
	}
// SPDX-SnippetEnd

	UndrawOutline();

	poseView->SortPoses();
	poseView->Invalidate();
}


bool
ColumnDragState::ValueChanged(BPoint)
{
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
ColumnDragState::DrawPressNoOutline()
{
	fTitleView->SetTracking(fTitle);
}


void
ColumnDragState::DrawOutline(float pos)
{
	fTitleView->SetTracking(fTitle, fTitle->Bounds().OffsetByCopy(pos, 0));
}


void
ColumnDragState::UndrawOutline()
{
	fTitleView->SetTracking(NULL);
}
// SPDX-SnippetEnd
