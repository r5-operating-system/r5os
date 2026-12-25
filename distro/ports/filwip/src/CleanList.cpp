/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The list with a box, a name and a sentence for each item.
 */


#include "CleanList.h"

#include <Catalog.h>
#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Looper.h>
#include <StringFormat.h>
#include <StringForSize.h>
#include <Window.h>

#include <math.h>

#include <algorithm>

#include "CleanItems.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CleanList"


namespace {


// Pixels at 12 points.
float
px(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


BFont
small_font()
{
	BFont font(be_plain_font);
	font.SetSize(roundf(font.Size() * 11 / 12));
	return font;
}


float
line_height(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent) + ceilf(height.descent) + px(2);
}


float
ascent(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent) + px(1);
}


rgb_color
quiet(rgb_color background, rgb_color text)
{
	return mix_color(background, text, 160);
}


}	// namespace


// #pragma mark - GroupRow


GroupRow::GroupRow(const char* name)
	:
	fName(name)
{
	SetEnabled(false);
}


void
GroupRow::DrawItem(BView* owner, BRect frame, bool)
{
	const rgb_color background = ui_color(B_LIST_BACKGROUND_COLOR);
	owner->PushState();
	owner->SetHighColor(background);
	owner->FillRect(frame);
	owner->SetLowColor(background);
	owner->SetHighColor(quiet(background, ui_color(B_LIST_ITEM_TEXT_COLOR)));
	BFont font(small_font());
	font.SetFace(B_BOLD_FACE);
	owner->SetFont(&font);
	owner->DrawString(fName, BPoint(frame.left + px(12),
		frame.top + px(9) + ascent(font)));
	owner->PopState();
}


void
GroupRow::Update(BView*, const BFont*)
{
	SetHeight(px(9) + line_height(small_font()) + px(3) - 1);
}


// #pragma mark - CleanRow


CleanRow::CleanRow(int32 item)
	:
	fItem(item),
	fName(item_name(item)),
	fText(item_text(item)),
	fFiles(0),
	fFolders(0),
	fBytes(0),
	fFailed(0),
	fChecked(false)
{
}


void
CleanRow::SetChecked(bool checked)
{
	fChecked = checked;
}


void
CleanRow::SetCount(int64 files, int64 folders, int64 bytes, int64 failed)
{
	fFiles = files;
	fFolders = folders;
	fBytes = bytes;
	fFailed = failed;
	fSize = "";
	if (files > 0) {
		char size[64];
		fSize = string_for_size((double)bytes, size, sizeof(size));
	} else if (folders > 0) {
		BStringFormat format(B_TRANSLATE("{0, plural, one{# folder} "
			"other{# folders}}"));
		format.Format(fSize, folders);
	} else if (failed == 0)
		fSize = B_TRANSLATE("Empty");
}


void
CleanRow::SetBlockedBy(const char* program)
{
	fProgram = program;
}


bool
CleanRow::WillErase() const
{
	return fChecked && fFiles + fFolders > 0 && !IsBlocked();
}


void
CleanRow::DrawItem(BView* owner, BRect frame, bool)
{
	const bool selected = IsSelected() && owner->IsFocus();
	const rgb_color background = ui_color(selected
		? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR);
	const rgb_color text = ui_color(selected
		? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);
	const rgb_color soft = quiet(background, text);

	owner->PushState();
	owner->SetHighColor(background);
	owner->FillRect(frame);
	owner->SetHighColor(mix_color(background, text, 24));
	owner->StrokeLine(frame.LeftBottom(), frame.RightBottom());
	owner->SetLowColor(background);
	owner->SetDrawingMode(B_OP_OVER);

	const float side = px(14);
	BRect box(0, 0, side, side);
	box.OffsetTo(frame.left + px(12),
		floorf((frame.top + frame.bottom - side) / 2));
	uint32 flags = fChecked ? BControlLook::B_ACTIVATED : 0;
	if (IsBlocked())
		flags |= BControlLook::B_DISABLED;
	BRect drawn(box);
	be_control_look->DrawCheckBox(owner, drawn, box,
		ui_color(B_CONTROL_BACKGROUND_COLOR), flags);

	BFont bold(be_plain_font);
	bold.SetFace(B_BOLD_FACE);
	const BFont small(small_font());
	const float left = box.right + px(12);
	float right = frame.right - px(12);

	owner->SetFont(&bold);
	owner->SetHighColor(fFiles + fFolders > 0 && !IsBlocked() ? text : soft);
	const float middle = floorf((frame.top + frame.bottom
		- line_height(bold)) / 2) + ascent(bold);
	right -= bold.StringWidth(fSize);
	owner->DrawString(fSize, BPoint(right, middle));
	right -= px(12);

	BString name(fName);
	bold.TruncateString(&name, B_TRUNCATE_END, std::max(0.f, right - left));
	owner->SetHighColor(IsBlocked() ? soft : text);
	owner->DrawString(name, BPoint(left,
		frame.top + px(7) + ascent(bold)));

	BString line(fText);
	if (IsBlocked()) {
		line = B_TRANSLATE("Close %program% first");
		line.ReplaceFirst("%program%", fProgram);
	} else if (fFailed > 0) {
		line = fFiles + fFolders > 0
			? B_TRANSLATE("Part of it cannot be read, or is not yours")
			: B_TRANSLATE("Cannot be read, or is not yours");
	} else if (fDisks.Length() > 0) {
		line = B_TRANSLATE("What you threw away, on %disks%");
		line.ReplaceFirst("%disks%", fDisks);
	}
	small.TruncateString(&line, B_TRUNCATE_END, std::max(0.f, right - left));
	owner->SetFont(&small);
	owner->SetHighColor(soft);
	owner->DrawString(line, BPoint(left,
		frame.top + px(7) + line_height(bold) + ascent(small)));
	owner->PopState();
}


void
CleanRow::Update(BView*, const BFont*)
{
	BFont bold(be_plain_font);
	bold.SetFace(B_BOLD_FACE);
	SetHeight(px(7) * 2 + line_height(bold) + line_height(small_font()));
}


// #pragma mark - CleanList


CleanList::CleanList()
	:
	BListView("items", B_SINGLE_SELECTION_LIST,
		B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE | B_FRAME_EVENTS | B_NAVIGABLE),
	fFrozen(false)
{
}


void
CleanList::MessageReceived(BMessage* message)
{
	BListView::MessageReceived(message);
	// SetFont() asks every row for its height again.
	if (message->what == B_FONTS_UPDATED)
		SetFont(be_plain_font);
	else if (message->what == B_COLORS_UPDATED)
		Invalidate();
}


void
CleanList::MouseDown(BPoint where)
{
	const int32 index = IndexOf(where);
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	if (RowAt(index) == NULL || (buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
		return;
	MakeFocus(true);
	Select(index);
	_Toggle(index);
}


void
CleanList::KeyDown(const char* bytes, int32 numBytes)
{
	if (bytes[0] == B_SPACE || bytes[0] == B_ENTER)
		_Toggle(CurrentSelection());
	else
		BListView::KeyDown(bytes, numBytes);
}


void
CleanList::MakeFocus(bool focus)
{
	BListView::MakeFocus(focus);
	// The chosen row is only marked while the keyboard works here.
	if (CurrentSelection() >= 0)
		InvalidateItem(CurrentSelection());
}


BSize
CleanList::MinSize()
{
	return BSize(px(300), px(160));
}


// All rows, so that the first window shows them without a scroll bar.
BSize
CleanList::PreferredSize()
{
	float height = 0;
	for (int32 i = 0; i < CountItems(); i++)
		height += ceilf(ItemAt(i)->Height());
	return BSize(px(440), height - 1);
}


CleanRow*
CleanList::RowAt(int32 index) const
{
	return dynamic_cast<CleanRow*>(ItemAt(index));
}


CleanRow*
CleanList::RowFor(int32 item) const
{
	for (int32 i = 0; i < CountItems(); i++) {
		CleanRow* row = RowAt(i);
		if (row != NULL && row->Item() == item)
			return row;
	}
	return NULL;
}


void
CleanList::_Toggle(int32 index)
{
	CleanRow* row = RowAt(index);
	if (row == NULL || row->IsBlocked() || fFrozen)
		return;
	row->SetChecked(!row->IsChecked());
	InvalidateItem(index);
	Window()->PostMessage(kMsgRowToggled);
}
