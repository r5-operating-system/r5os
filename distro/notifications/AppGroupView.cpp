/*
 * Copyright 2010-2017, Haiku, Inc. All Rights Reserved.
 * Copyright 2008-2009, Pier Luigi Fiorini. All Rights Reserved.
 * Copyright 2004-2008, Michael Davidson. All Rights Reserved.
 * Copyright 2004-2007, Mikael Eiman. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Davidson, slaad@bong.com.au
 *		Mikael Eiman, mikael@eiman.tv
 *		Pier Luigi Fiorini, pierluigi.fiorini@gmail.com
 *		Brian Hill, supernova@tycho.email
 */

#include <algorithm>

#include <Beep.h>
#include <ControlLook.h>
#include <GroupLayout.h>
#include <GroupView.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Bitmap.h>
#include <MessageRunner.h>
#include <Notification.h>
#include <Window.h>
#include <syslog.h>

#include <R5Icons.h>
// SPDX-SnippetEnd

#include "AppGroupView.h"

#include "NotificationWindow.h"
#include "NotificationView.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "NotificationStyle.h"


// The R5 look: a group's × with other groups on screen fades, then closes up
static const uint32 kGroupAnimate = 'r5ga';
static const bigtime_t kGroupFadeOut = 150000;
static const bigtime_t kGroupCloseUp = 150000;


static float
group_ease_out(float t)
{
	if (t >= 1.0f)
		return 1.0f;
	if (t <= 0.0f)
		return 0.0f;
	float rest = 1.0f - t;
	return 1.0f - rest * rest * rest;
}
// SPDX-SnippetEnd


AppGroupView::AppGroupView(const BMessenger& messenger, const char* label)
	:
	BGroupView("appGroup", B_VERTICAL, 0),
	fLabel(label),
	fMessenger(messenger),
	fCollapsed(false),
	fCloseClicked(false),
	fPreviewModeOn(false)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	,
	fGlyph(NULL),
	fClosing(false),
	fCloseStart(0),
	fCloseFrom(0),
	fAnimRunner(NULL)
// SPDX-SnippetEnd
{
	SetFlags(Flags() | B_WILL_DRAW);

	fHeaderSize = be_bold_font->Size() + be_control_look->ComposeSpacing(B_USE_ITEM_SPACING);
	static_cast<BGroupLayout*>(GetLayout())->SetInsets(0, fHeaderSize, 0, 0);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (notification_look().IsR5()) {
		fHeaderSize = _HeaderSizeR5();
		static_cast<BGroupLayout*>(GetLayout())->SetInsets(0, fHeaderSize, 0,
			0);
	}
	style_notification_view(this);
// SPDX-SnippetEnd
}


void
AppGroupView::Draw(BRect updateRect)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (notification_look().IsR5()) {
		_DrawR5(updateRect);
		return;
	}
// SPDX-SnippetEnd
	rgb_color menuColor = ViewColor();
	BRect bounds = Bounds();
	bounds.bottom = bounds.top + fHeaderSize;

	// Draw the header background
	SetHighColor(tint_color(menuColor, 1.22));
	SetLowColor(ui_color(B_PANEL_BACKGROUND_COLOR));
	StrokeLine(bounds.LeftTop(), bounds.LeftBottom());
	uint32 borders = BControlLook::B_TOP_BORDER | BControlLook::B_BOTTOM_BORDER
		| BControlLook::B_RIGHT_BORDER;
	be_control_look->DrawButtonBackground(this, bounds, bounds, menuColor, 0, borders);

	// Draw the buttons
	float buttonSize = CloseButtonSize();
	float arrowButtonSize = buttonSize * 1.5;
		// make arrow button a bit larger

	fCollapseRect.top = (fHeaderSize - arrowButtonSize) / 2;
	fCollapseRect.left = buttonSize + 1;
		// button left padding
	fCollapseRect.right = fCollapseRect.left + arrowButtonSize;
	fCollapseRect.bottom = fCollapseRect.top + arrowButtonSize;

	fCloseRect = bounds;
	fCloseRect.top = (fHeaderSize - buttonSize) / 2;
	fCloseRect.right -= buttonSize - 1;
	fCloseRect.left = fCloseRect.right - buttonSize;
	fCloseRect.bottom = fCloseRect.top + buttonSize;

	SetPenSize(1);

	// Draw the arrow button
	uint32 direction = fCollapsed ? BControlLook::B_DOWN_ARROW : BControlLook::B_UP_ARROW;
	be_control_look->DrawArrowShape(this, fCollapseRect, fCollapseRect, LowColor(), direction, 0,
		LowColor().IsLight() ? B_DARKEN_3_TINT : B_LIGHTEN_2_TINT);

	// Draw the dismiss widget
	DrawCloseButton(updateRect);

	// Draw the label
	SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
	BString label = fLabel;
	if (fCollapsed)
		label << " (" << fInfo.size() << ")";

	SetFont(be_bold_font);
	font_height fontHeight;
	GetFontHeight(&fontHeight);
	float y = (bounds.top + bounds.bottom - ceilf(fontHeight.ascent)
		- ceilf(fontHeight.descent)) / 2.0 + ceilf(fontHeight.ascent);

	float x = fCollapseRect.right + buttonSize * 1.5;
	DrawString(label.String(), BPoint(x, y));
}


void
AppGroupView::DrawCloseButton(const BRect& updateRect)
{
	PushState();
	BRect closeRect = fCloseRect;

	rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
	float tint = ui_color(B_PANEL_BACKGROUND_COLOR).IsLight() ? B_DARKEN_2_TINT : B_LIGHTEN_2_TINT;

	if (fCloseClicked) {
		BRect buttonRect(closeRect.InsetByCopy(-4, -4));
		be_control_look->DrawButtonFrame(this, buttonRect, updateRect, base, base,
			BControlLook::B_ACTIVATED | BControlLook::B_BLEND_FRAME);
		be_control_look->DrawButtonBackground(this, buttonRect, updateRect, base,
			BControlLook::B_ACTIVATED);
		tint *= 1.2;
		closeRect.OffsetBy(1, 1);
	}

	base = tint_color(base, tint);
	SetHighColor(base);
	SetPenSize(2);
	StrokeLine(closeRect.LeftTop(), closeRect.RightBottom());
	StrokeLine(closeRect.LeftBottom(), closeRect.RightTop());
	PopState();
}


float
AppGroupView::CloseButtonSize() const
{
	return be_control_look->DefaultLabelSpacing() + 1;
}


void
AppGroupView::MouseDown(BPoint point)
{
	// Preview Mode ignores any mouse clicks
	if (fPreviewModeOn)
		return;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fClosing)
		return;
// SPDX-SnippetEnd

	if (BRect(fCloseRect).InsetBySelf(-5, -5).Contains(point)) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (_StartCloseR5())
			return;
		_Close();
// SPDX-SnippetEnd
	} else if (BRect(fCollapseRect).InsetBySelf(-5, -5).Contains(point)) {
		fCollapsed = !fCollapsed;
		int32 children = fInfo.size();
		if (fCollapsed) {
			for (int32 i = 0; i < children; i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// the row's own state: IsHidden() with no view also
				// answers for the window, and a Hide() or Show() that
				// does not match moves the show level for good
				if (!fInfo[i]->IsHidden(fInfo[i]))
// SPDX-SnippetEnd
					fInfo[i]->Hide();
			}
			GetLayout()->SetExplicitMaxSize(GetLayout()->MinSize());
		} else {
			for (int32 i = 0; i < children; i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				if (fInfo[i]->IsHidden(fInfo[i]))
// SPDX-SnippetEnd
					fInfo[i]->Show();
			}
			GetLayout()->SetExplicitMaxSize(BSize(B_SIZE_UNSET, B_SIZE_UNSET));
		}

		InvalidateLayout();
		Invalidate(); // Need to redraw the collapse indicator and title
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		NotificationWindow* window = dynamic_cast<NotificationWindow*>(
			Window());
		if (window != NULL)
			window->Relayout();
// SPDX-SnippetEnd
	}
}


void
AppGroupView::MessageReceived(BMessage* msg)
{
	switch (msg->what) {
		case kRemoveView:
		{
			NotificationView* view = NULL;
			if (msg->FindPointer("view", (void**)&view) != B_OK)
				return;

			infoview_t::iterator vIt = find(fInfo.begin(), fInfo.end(), view);
			if (vIt == fInfo.end())
				break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The R5 look: the row fades out and closes up first, unless
			// it is the last one on screen (the window then fades out
			// itself, set_window_transition())
			if (!msg->GetBool("r5:done", false)
				&& (fInfo.size() > 1 || _CountGroups() > 1)
				&& view->StartRemove()) {
				break;
			}
// SPDX-SnippetEnd

			fInfo.erase(vIt);
			view->RemoveSelf();
			delete view;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			syslog(LOG_INFO, "notification_server: row removed from %s "
				"(animated %d), %d left", fLabel.String(),
				msg->GetBool("r5:done", false), (int)fInfo.size());
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			InvalidateLayout();
			if (HasChildren()) {
				NotificationWindow* window
					= dynamic_cast<NotificationWindow*>(Window());
				if (window != NULL)
					window->Relayout();
			}
// SPDX-SnippetEnd

			fMessenger.SendMessage(msg);

			if (!this->HasChildren()) {
				Hide();
				BMessage removeSelfMessage(kRemoveGroupView);
				removeSelfMessage.AddPointer("view", this);
				fMessenger.SendMessage(&removeSelfMessage);
			}

			break;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kGroupAnimate:
			_AnimateClose();
			break;
// SPDX-SnippetEnd
		default:
			BView::MessageReceived(msg);
	}
}


void
AppGroupView::AddInfo(NotificationView* view)
{
	BString id = view->MessageID();
	bool found = false;

	if (id.Length() > 0) {
		int32 children = fInfo.size();
		for (int32 i = 0; i < children; i++) {
			if (id == fInfo[i]->MessageID()) {
				NotificationView* oldView = fInfo[i];
				if(view->ProgressPercent() != oldView->ProgressPercent()
					&& view->ProgressPercent() >= 0) {
					system_beep("Notification progress");
				}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// In place (29 Nov 2026): the row keeps its place and is
				// not drawn again from nothing, so a progress update does
				// not flicker or move to the end
				oldView->Update(view->DetachNotification(), view->Timeout());
				delete view;
				found = true;
				if (oldView->IsHidden(oldView) && !fCollapsed)
					oldView->Show();
				Invalidate();
				return;
// SPDX-SnippetEnd
			}
		}
	}

	// Invalidate all children to show or hide the close buttons in the
	// notification view
	int32 children = fInfo.size();
	for (int32 i = 0; i < children; i++) {
		fInfo[i]->Invalidate();
	}

	if (!found) {
		if(view->ProgressPercent() >= 0)
			system_beep("Notification progress");
		fInfo.push_back(view);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fSignature.Length() == 0 && view->SourceSignature() != NULL) {
		fSignature = view->SourceSignature();
		delete fGlyph;
		fGlyph = NULL;
	}
	bool onScreen = Window() != NULL && !Window()->IsHidden() && !IsHidden();
// SPDX-SnippetEnd
	GetLayout()->AddView(view);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The row sets its height when it is attached; to a group that was
	// laid out already, that change did not reach the group (QEMU, 29
	// Nov 2026: a second row of a group was not shown)
	view->InvalidateLayout();
	InvalidateLayout();
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// the group's own state: IsHidden() also answers for the hidden
	// window, and the extra Show() left the group at show level -1
	if (IsHidden(this))
		Show();
// SPDX-SnippetEnd
	if (view->IsHidden(view) && !fCollapsed)
		view->Show();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// a new row in a window already on screen fades in; a window that
	// shows slides and fades in as a whole (set_window_transition())
	if (onScreen && !fCollapsed)
		view->StartFadeIn();
// SPDX-SnippetEnd
}


void
AppGroupView::SetPreviewModeOn(bool enabled)
{
	fPreviewModeOn = enabled;
}


const BString&
AppGroupView::Group() const
{
	return fLabel;
}


void
AppGroupView::SetGroup(const char* group)
{
	fLabel.SetTo(group);
	Invalidate();
}


bool
AppGroupView::HasChildren()
{
	return !fInfo.empty();
}


int32
AppGroupView::ChildrenCount()
{
	return fInfo.size();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
AppGroupView::~AppGroupView()
{
	delete fAnimRunner;
	delete fGlyph;
}


void
AppGroupView::ApplyStyle()
{
	if (notification_look().IsR5())
		fHeaderSize = _HeaderSizeR5();
	else {
		fHeaderSize = be_bold_font->Size()
			+ be_control_look->ComposeSpacing(B_USE_ITEM_SPACING);
	}
	static_cast<BGroupLayout*>(GetLayout())->SetInsets(0, fHeaderSize, 0, 0);
	delete fGlyph;
	fGlyph = NULL;
	style_notification_view(this);
	for (size_t i = 0; i < fInfo.size(); i++)
		fInfo[i]->ApplyStyle();
	if (fCollapsed)
		GetLayout()->SetExplicitMaxSize(GetLayout()->MinSize());
	InvalidateLayout();
	Invalidate();
}


void
AppGroupView::LogState(BString& out)
{
	out << "[" << (fLabel.Length() > 0 ? fLabel.String() : "-")
		<< " hidden " << (int32)(IsHidden(this) ? 1 : 0)
		<< " fold " << (int32)fCollapsed << " closing " << (int32)fClosing
		<< " head " << fHeaderSize << " want " << WantedHeight()
		<< " is " << (Bounds().Height() + 1) << " rows";
	for (size_t i = 0; i < fInfo.size(); i++) {
		NotificationView* row = fInfo[i];
		out << " " << (row->IsHidden(row) ? "h" : "")
			<< (row->IsRemoving() ? "r" : "")
			<< (row->Parent() == this ? "" : "x")
			<< row->ExplicitMaxSize().height << "/"
			<< (row->Bounds().Height() + 1);
	}
	out << "]";
}


float
AppGroupView::WantedHeight()
{
	if (fClosing && ExplicitMaxSize().height != B_SIZE_UNSET)
		return ExplicitMaxSize().height + 1;
	float height = fHeaderSize;
	if (fCollapsed)
		return height;
	for (size_t i = 0; i < fInfo.size(); i++) {
		NotificationView* row = fInfo[i];
		if (row->IsHidden(row))
			continue;
		BSize size = row->ExplicitMaxSize();
		if (size.height != B_SIZE_UNSET && size.height < B_SIZE_UNLIMITED)
			height += size.height + 1;
		else
			height += row->MinSize().height + 1;
	}
	return height;
}


void
AppGroupView::TimeChanged()
{
	for (size_t i = 0; i < fInfo.size(); i++)
		fInfo[i]->TimeChanged();
}


float
AppGroupView::_HeaderSizeR5() const
{
	const NotificationLook& look = notification_look();
	font_height fh;
	look.headerFont.GetHeight(&fh);
	float text = ceilf(fh.ascent) + ceilf(fh.descent);
	float line = std::max(text, (float)look.Size(14));
	// padding 8 12 4 12
	return look.Size(8) + line + look.Size(4);
}


void
AppGroupView::_LayoutButtonsR5()
{
	const NotificationLook& look = notification_look();
	float line = fHeaderSize - look.Size(8) - look.Size(4);
	float middle = look.Size(8) + line / 2;
	float side = look.Size(8);
	float right = Bounds().right - look.Size(12);
	fCloseRect.Set(right - side + 1, floorf(middle - side / 2),
		right, floorf(middle - side / 2) + side - 1);
	float chevron = look.Size(10);
	float chevronRight = fCloseRect.left - look.Size(12);
	fCollapseRect.Set(chevronRight - chevron + 1,
		floorf(middle - chevron / 2), chevronRight,
		floorf(middle - chevron / 2) + chevron - 1);
}


void
AppGroupView::_DrawR5(BRect updateRect)
{
	const NotificationLook& look = notification_look();
	float alpha = 1.0f;
	if (fClosing) {
		alpha = 1.0f - std::min(1.0f,
			(float)(system_time() - fCloseStart) / kGroupFadeOut);
	}
	_LayoutButtonsR5();
	if (alpha <= 0)
		return;
	PushState();
	begin_r5_drawing(this);
	BRect bounds = Bounds();

	// a separator to the group above, inset 12
	if (Parent() != NULL && Parent()->ChildAt(0) != this) {
		SetHighColor(faded(look.separator, alpha));
		StrokeLine(BPoint(look.Size(12), 0),
			BPoint(bounds.right - look.Size(12), 0));
	}

	float line = fHeaderSize - look.Size(8) - look.Size(4);
	float top = look.Size(8);
	float x = look.Size(12);

	// the application's small glyph
	float glyphSide = look.Size(14);
	if (fGlyph == NULL && fSignature.Length() > 0)
		fGlyph = r5_mime_icon_bitmap(fSignature.String(), glyphSide);
	if (fGlyph != NULL) {
		BRect glyph(0, 0, glyphSide - 1, glyphSide - 1);
		glyph.OffsetTo(x, floorf(top + (line - glyphSide) / 2));
		BBitmap* faint = alpha < 1.0f ? faded_bitmap(fGlyph, alpha) : NULL;
		DrawBitmap(faint != NULL ? faint : fGlyph, fGlyph->Bounds(), glyph);
		delete faint;
		x += glyphSide + look.Size(6);
	}

	// the name
	SetFont(&look.headerFont);
	font_height fh;
	look.headerFont.GetHeight(&fh);
	float baseline = floorf(top + (line - ceilf(fh.ascent)
		- ceilf(fh.descent)) / 2 + ceilf(fh.ascent));
	BString label = fLabel;
	if (fCollapsed)
		label << " (" << fInfo.size() << ")";
	TruncateString(&label, B_TRUNCATE_END,
		fCollapseRect.left - look.Size(8) - x);
	SetHighColor(faded(look.header, alpha));
	DrawString(label.String(), BPoint(x, baseline));

	// the chevron (up: collapse, down: expand) and the ×
	SetPenSize(std::max(1.0f, look.Size(1.5f)));
	BRect c = fCollapseRect.InsetByCopy(look.Size(1), look.Size(3));
	BPoint mid((c.left + c.right) / 2, fCollapsed ? c.bottom : c.top);
	float edge = fCollapsed ? c.top : c.bottom;
	StrokeLine(BPoint(c.left, edge), mid);
	StrokeLine(mid, BPoint(c.right, edge));
	StrokeLine(fCloseRect.LeftTop(), fCloseRect.RightBottom());
	StrokeLine(fCloseRect.LeftBottom(), fCloseRect.RightTop());
	PopState();
}


int32
AppGroupView::_CountGroups() const
{
	int32 count = 0;
	BView* parent = Parent();
	for (int32 i = 0; parent != NULL && i < parent->CountChildren(); i++) {
		AppGroupView* group = dynamic_cast<AppGroupView*>(
			parent->ChildAt(i));
		if (group != NULL && !group->IsHidden(group) && !group->fClosing)
			count++;
	}
	return count;
}


void
AppGroupView::_Close()
{
	// Haiku's close of the group
	int32 children = fInfo.size();
	for (int32 i = 0; i < children; i++) {
		fInfo[i]->RemoveSelf();
		delete fInfo[i];
	}

	fInfo.clear();

	// Remove ourselves from the parent view
	BMessage message(kRemoveGroupView);
	message.AddPointer("view", this);
	fMessenger.SendMessage(&message);
}


bool
AppGroupView::_StartCloseR5()
{
	const NotificationLook& look = notification_look();
	if (!look.IsR5() || !look.animate || _CountGroups() < 2
		|| Window() == NULL || Window()->IsHidden())
		return false;
	fClosing = true;
	fCloseStart = system_time();
	fCloseFrom = Bounds().Height() + 1;
	BMessage step(kGroupAnimate);
	fAnimRunner = new BMessageRunner(BMessenger(this), &step, 16000);
	return true;
}


void
AppGroupView::_AnimateClose()
{
	bigtime_t took = system_time() - fCloseStart;
	if (took < kGroupFadeOut) {
		float alpha = 1.0f - (float)took / kGroupFadeOut;
		for (size_t i = 0; i < fInfo.size(); i++)
			fInfo[i]->SetGroupAlpha(alpha);
		Invalidate();
		return;
	}
	for (size_t i = 0; i < fInfo.size(); i++)
		fInfo[i]->SetGroupAlpha(0);
	took -= kGroupFadeOut;
	if (took >= kGroupCloseUp) {
		delete fAnimRunner;
		fAnimRunner = NULL;
		_Close();
		return;
	}
	float height = floorf(fCloseFrom
		* (1.0f - group_ease_out((float)took / kGroupCloseUp)));
	SetExplicitMinSize(BSize(B_SIZE_UNSET, height));
	SetExplicitMaxSize(BSize(B_SIZE_UNSET, height));
	InvalidateLayout();
	Invalidate();
	NotificationWindow* window = dynamic_cast<NotificationWindow*>(Window());
	if (window != NULL)
		window->Relayout();
}
// SPDX-SnippetEnd
