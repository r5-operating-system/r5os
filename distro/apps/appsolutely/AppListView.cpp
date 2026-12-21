/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "AppListView.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <InterfaceDefs.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <PopUpMenu.h>
#include <Window.h>

#include <algorithm>

#include "Model.h"
#include "StoreCatalog.h"
#include "StoreMessages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AppListView"


static const rgb_color kR5Gold = { 201, 162, 39, 255 };


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static BFont
small_font()
{
	BFont font(be_plain_font);
	font.SetSize(std::max(9.0f, floorf(font.Size() * 0.85f)));
	return font;
}


static float
line_height(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


static float
ascent_of(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent);
}


/*!	Breaks \a text into lines no wider than \a width; a line break in the
	text starts a new line.
*/
static void
wrap_text(const BString& text, const BFont& font, float width,
	std::vector<BString>& lines)
{
	lines.clear();
	int32 start = 0;
	while (start <= text.Length()) {
		int32 end = text.FindFirst('\n', start);
		if (end < 0)
			end = text.Length();
		BString paragraph;
		text.CopyInto(paragraph, start, end - start);
		start = end + 1;

		BString line;
		int32 wordStart = 0;
		while (wordStart < paragraph.Length()) {
			int32 wordEnd = paragraph.FindFirst(' ', wordStart);
			if (wordEnd < 0)
				wordEnd = paragraph.Length();
			BString word;
			paragraph.CopyInto(word, wordStart, wordEnd - wordStart);
			wordStart = wordEnd + 1;

			BString candidate(line);
			if (!candidate.IsEmpty())
				candidate << ' ';
			candidate << word;
			if (!line.IsEmpty() && font.StringWidth(candidate.String()) > width) {
				lines.push_back(line);
				line = word;
			} else
				line = candidate;
		}
		lines.push_back(line);
		if (end >= text.Length())
			break;
	}
}


// #pragma mark - AppRowItem


AppRowItem::AppRowItem(const char* packageName, const char* title, const char* line)
	:
	BListItem(),
	fPackageName(packageName),
	fTitle(title),
	fLine(line),
	fIcon(NULL),
	fIconTried(false),
	fMadeForR5(false),
	fOpen(false),
	fDimmed(false)
{
}


AppRowItem::~AppRowItem()
{
	delete fIcon;
}


const BString&
AppRowItem::PackageName() const
{
	return fPackageName;
}


void
AppRowItem::SetDepot(const char* depot)
{
	fDepot = depot;
}


const BString&
AppRowItem::Depot() const
{
	return fDepot;
}


void
AppRowItem::SetMadeForR5(bool madeForR5)
{
	fMadeForR5 = madeForR5;
}


void
AppRowItem::SetLineNote(const char* note)
{
	fLineNote = note;
}


void
AppRowItem::AddColumn(const char* text, float width)
{
	Column column;
	column.text = text;
	column.width = width;
	fColumns.push_back(column);
}


void
AppRowItem::AddAction(const char* label, uint32 what, bool accent)
{
	Action action;
	action.label = label;
	action.what = what;
	action.accent = accent;
	fActions.push_back(action);
}


void
AppRowItem::SetDetail(const char* detail)
{
	fDetail = detail;
	fDetail.Trim();
}


bool
AppRowItem::HasDetail() const
{
	return !fDetail.IsEmpty();
}


void
AppRowItem::SetOpen(bool open)
{
	fOpen = open && HasDetail();
}


bool
AppRowItem::IsOpen() const
{
	return fOpen;
}


void
AppRowItem::SetDimmed(bool dimmed)
{
	fDimmed = dimmed;
}


float
AppRowItem::_ActionWidth(const BFont& font, const Action& action) const
{
	return ceilf(font.StringWidth(action.label.String()) + 20 * unit());
}


/*!	The frame of action \a index; the actions sit at the right end of the
	row's first part, the last one rightmost.
*/
BRect
AppRowItem::_ActionFrame(BRect frame, int32 index, const BFont& font) const
{
	float u = unit();
	float height = line_height(font) + roundf(8 * u);
	float top = frame.top + roundf(10 * u);
	float right = frame.right - roundf(10 * u);
	for (int32 i = static_cast<int32>(fActions.size()) - 1; i > index; i--)
		right -= _ActionWidth(font, fActions[i]) + roundf(6 * u);
	float width = _ActionWidth(font, fActions[index]);
	return BRect(right - width, top, right, top + height);
}


int32
AppRowItem::ActionAt(BPoint where, BRect frame) const
{
	for (size_t i = 0; i < fActions.size(); i++) {
		if (_ActionFrame(frame, i, *be_plain_font).Contains(where))
			return i;
	}
	return -1;
}


uint32
AppRowItem::ActionWhat(int32 index) const
{
	if (index < 0 || index >= static_cast<int32>(fActions.size()))
		return 0;
	return fActions[index].what;
}


void
AppRowItem::_LoadIcon(BView* owner)
{
	if (fIconTried)
		return;
	fIconTried = true;
	AppListView* list = dynamic_cast<AppListView*>(owner);
	if (list == NULL || list->StoreModel() == NULL)
		return;
	fIcon = StoreCatalog::Icon(*list->StoreModel(), fPackageName, roundf(32 * unit()));
}


void
AppRowItem::Update(BView* owner, const BFont* font)
{
	float u = unit();
	BFont bold(be_bold_font);
	BFont small = small_font();

	float textHeight = line_height(bold) + line_height(*font);
	if (!fLineNote.IsEmpty())
		textHeight += line_height(small);
	float height = std::max(roundf(32 * u), textHeight) + roundf(20 * u);

	fDetailLines.clear();
	if (fOpen) {
		float width = owner->Bounds().Width() - roundf(60 * u);
		wrap_text(fDetail, *font, std::max(width, 100.0f), fDetailLines);
		height += fDetailLines.size() * line_height(*font) + roundf(8 * u);
	}

	SetHeight(height);
	SetWidth(owner->Bounds().Width());
}


void
AppRowItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	_LoadIcon(owner);

	float u = unit();
	rgb_color base = ui_color(B_LIST_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_LIST_ITEM_TEXT_COLOR);
	if (IsSelected()) {
		base = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);
		text = ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR);
	}
	rgb_color gray = mix_color(base, text, 150);
	if (fDimmed)
		text = gray;

	owner->PushState();
	owner->SetLowColor(base);
	owner->FillRect(frame, B_SOLID_LOW);

	// a quiet line between rows
	owner->SetHighColor(mix_color(base, text, 30));
	owner->StrokeLine(frame.LeftBottom(), frame.RightBottom());

	BFont plain(be_plain_font);
	BFont bold(be_bold_font);
	BFont small = small_font();

	float iconSide = roundf(32 * u);
	float left = frame.left + roundf(10 * u);
	float top = frame.top + roundf(10 * u);
	if (fIcon != NULL) {
		owner->SetDrawingMode(B_OP_ALPHA);
		owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		if (fDimmed)
			owner->SetHighColor(0, 0, 0, 120);
		owner->DrawBitmap(fIcon, BRect(left, top, left + iconSide - 1, top + iconSide - 1));
		owner->SetDrawingMode(B_OP_OVER);
	}

	// the columns and the buttons from the right
	float right = frame.right - roundf(10 * u);
	if (!fActions.empty()) {
		right = _ActionFrame(frame, 0, plain).left - roundf(12 * u);
		for (size_t i = 0; i < fActions.size(); i++) {
			BRect button = _ActionFrame(frame, i, plain);
			if (fActions[i].accent) {
				owner->SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
				owner->FillRoundRect(button, roundf(4 * u), roundf(4 * u));
				owner->SetHighColor(255, 255, 255);
			} else {
				rgb_color buttonBase = ui_color(B_CONTROL_BACKGROUND_COLOR);
				BRect rect(button);
				be_control_look->DrawButtonFrame(owner, rect, frame, buttonBase, base);
				be_control_look->DrawButtonBackground(owner, rect, frame, buttonBase);
				owner->SetHighColor(ui_color(B_CONTROL_TEXT_COLOR));
			}
			owner->SetFont(&plain);
			float labelWidth = plain.StringWidth(fActions[i].label.String());
			owner->SetDrawingMode(B_OP_OVER);
			owner->DrawString(fActions[i].label.String(),
				BPoint(roundf(button.left + (button.Width() - labelWidth) / 2),
					roundf(button.top + roundf(4 * u) + ascent_of(plain))));
		}
	}

	owner->SetFont(&plain);
	float columnBaseline = top + ascent_of(bold);
	for (int32 i = static_cast<int32>(fColumns.size()) - 1; i >= 0; i--) {
		float width = roundf(fColumns[i].width * u);
		BString columnText(fColumns[i].text);
		owner->TruncateString(&columnText, B_TRUNCATE_END, width);
		owner->SetHighColor(gray);
		owner->DrawString(columnText.String(),
			BPoint(right - plain.StringWidth(columnText.String()), columnBaseline));
		right -= width + roundf(12 * u);
	}

	float textLeft = left + iconSide + roundf(10 * u);
	float textWidth = std::max(0.0f, right - textLeft);

	// the name, then the faint "Made for R5" (L23)
	BString title(fTitle);
	owner->SetFont(&bold);
	float labelWidth = 0;
	BString label;
	if (fMadeForR5) {
		label = B_TRANSLATE("Made for R5");
		labelWidth = small.StringWidth(label.String()) + roundf(14 * u);
	}
	owner->TruncateString(&title, B_TRUNCATE_END, std::max(0.0f, textWidth - labelWidth));
	owner->SetHighColor(text);
	float baseline = top + ascent_of(bold);
	owner->DrawString(title.String(), BPoint(textLeft, baseline));

	if (fMadeForR5) {
		float x = textLeft + bold.StringWidth(title.String()) + roundf(8 * u);
		float dot = roundf(3 * u);
		owner->SetHighColor(kR5Gold);
		owner->FillEllipse(BPoint(x + dot, baseline - roundf(4 * u)), dot, dot);
		owner->SetFont(&small);
		owner->SetHighColor(gray);
		owner->DrawString(label.String(), BPoint(x + 2 * dot + roundf(4 * u), baseline));
	}

	// the line and its note
	owner->SetFont(&plain);
	owner->SetHighColor(fDimmed ? gray : mix_color(base, text, 200));
	BString line(fLine);
	owner->TruncateString(&line, B_TRUNCATE_END, textWidth);
	baseline += line_height(plain);
	owner->DrawString(line.String(), BPoint(textLeft, baseline));

	if (!fLineNote.IsEmpty()) {
		owner->SetFont(&small);
		owner->SetHighColor(gray);
		BString note(fLineNote);
		owner->TruncateString(&note, B_TRUNCATE_END, textWidth);
		baseline += line_height(small);
		owner->DrawString(note.String(), BPoint(textLeft, baseline));
	}

	// an open row: what is new in that version
	if (fOpen && !fDetailLines.empty()) {
		owner->SetFont(&plain);
		owner->SetHighColor(text);
		float detailTop = std::max(top + iconSide, baseline) + roundf(8 * u);
		for (size_t i = 0; i < fDetailLines.size(); i++) {
			owner->DrawString(fDetailLines[i].String(),
				BPoint(textLeft, detailTop + ascent_of(plain)));
			detailTop += line_height(plain);
		}
	}

	owner->PopState();
}


// #pragma mark - AppListView


AppListView::AppListView(const char* name, Model* model)
	:
	BListView(name, B_SINGLE_SELECTION_LIST,
		B_WILL_DRAW | B_NAVIGABLE | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fModel(model),
	fContextMenu(false),
	fOpensApp(true),
	fOpenIndex(-1)
{
}


void
AppListView::SetOpensApp(bool opens)
{
	fOpensApp = opens;
}


/*!	A double click or Enter (BListView) opens the chosen row's app page. */
status_t
AppListView::Invoke(BMessage* message)
{
	AppRowItem* item = dynamic_cast<AppRowItem*>(ItemAt(CurrentSelection()));
	if (!fOpensApp || item == NULL)
		return BListView::Invoke(message);
	_SendAction(item, MSG_STORE_SHOW_APP);
	return B_OK;
}


Model*
AppListView::StoreModel() const
{
	return fModel;
}


void
AppListView::SetContextMenuEnabled(bool enabled)
{
	fContextMenu = enabled;
}


void
AppListView::SetEmptyText(const char* text)
{
	fEmptyText = text;
	Invalidate();
}


void
AppListView::AttachedToWindow()
{
	BListView::AttachedToWindow();
	if (Target() == NULL || !Messenger().IsValid())
		SetTarget(Window());
}


void
AppListView::Draw(BRect updateRect)
{
	BListView::Draw(updateRect);
	if (CountItems() > 0 || fEmptyText.IsEmpty())
		return;

	// nothing to show: say so in the middle
	SetHighColor(mix_color(ViewColor(), ui_color(B_LIST_ITEM_TEXT_COLOR), 150));
	BFont font(be_plain_font);
	SetFont(&font);
	float width = font.StringWidth(fEmptyText.String());
	BRect bounds(Bounds());
	DrawString(fEmptyText.String(), BPoint(roundf((bounds.Width() - width) / 2),
		roundf(bounds.top + 40 * unit())));
}


void
AppListView::MouseDown(BPoint where)
{
	int32 index = IndexOf(where);
	AppRowItem* item = dynamic_cast<AppRowItem*>(ItemAt(index));
	if (item != NULL) {
		int32 action = item->ActionAt(where, ItemFrame(index));
		if (action >= 0) {
			_SendAction(item, item->ActionWhat(action));
			return;
		}

		int32 buttons = 0;
		if (Window()->CurrentMessage() != NULL)
			Window()->CurrentMessage()->FindInt32("buttons", &buttons);
		if (fContextMenu && (buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
			Select(index);
			BPopUpMenu menu("row", false, false);
			menu.AddItem(new BMenuItem(B_TRANSLATE("Show in Tracker"), NULL));
			BMenuItem* chosen = menu.Go(ConvertToScreen(where), false, true);
			if (chosen != NULL)
				_SendAction(item, MSG_STORE_SHOW_IN_TRACKER);
			return;
		}
	}

	BListView::MouseDown(where);

	// One click on a row without a detail opens its app page, as a card
	// does; a row with a detail (Updates) shows that first. The arrow keys
	// only move the selection, and Enter opens (Invoke()).
	int32 clicks = 1;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("clicks", &clicks);
	if (fOpensApp && item != NULL && !item->HasDetail() && clicks == 1
		&& CurrentSelection() == index) {
		_SendAction(item, MSG_STORE_SHOW_APP);
	}
}


void
AppListView::SelectionChanged()
{
	BListView::SelectionChanged();

	// A row with a detail opens when it is chosen; the one open before
	// closes. SetFont() measures every row again (BListView::_UpdateItems).
	int32 selected = CurrentSelection();
	if (selected == fOpenIndex)
		return;

	bool changed = false;
	AppRowItem* previous = dynamic_cast<AppRowItem*>(ItemAt(fOpenIndex));
	if (previous != NULL && previous->IsOpen()) {
		previous->SetOpen(false);
		changed = true;
	}
	fOpenIndex = -1;

	AppRowItem* current = dynamic_cast<AppRowItem*>(ItemAt(selected));
	if (current != NULL && current->HasDetail()) {
		current->SetOpen(true);
		fOpenIndex = selected;
		changed = true;
	}

	if (changed && Window() != NULL) {
		BFont font;
		GetFont(&font);
		SetFont(&font);
		FrameResized(Bounds().Width(), Bounds().Height());
		Invalidate();
	}
}


void
AppListView::MakeEmptyAndDelete()
{
	for (int32 i = CountItems() - 1; i >= 0; i--)
		delete ItemAt(i);
	MakeEmpty();
	fOpenIndex = -1;
}


void
AppListView::_SendAction(AppRowItem* item, uint32 what)
{
	BMessage message(what);
	message.AddString(STORE_KEY_NAME, item->PackageName());
	message.AddString(STORE_KEY_DEPOT, item->Depot());
	// on the window's thread: never wait on a full port
	Messenger().SendMessage(&message, static_cast<BHandler*>(NULL), 0);
}
