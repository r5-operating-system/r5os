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


#include "SourceListView.h"

#include "R5ModernStyle.h"
#include "WindowEffects.h"

#include <Bitmap.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>


namespace BAppearanceKit {


static const char* kItemClassName = "BAppearanceKit::BSourceListItem";
static const char* kListClassName = "BAppearanceKit::BSourceListView";


// Sizes are u * n: the mockup's pixels at the default font size of 12
// (docs/design/mail-mockup/sendan.html, the folder column).
static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


// The height of one line of text, as the mockup's line height of 1.35.
static float
line_height(float fontSize)
{
	return roundf(fontSize * 1.35f);
}


static rgb_color
list_background(const BView* owner)
{
	rgb_color color = owner->ViewColor();
	if (color == B_TRANSPARENT_COLOR)
		color = ui_color(B_PANEL_BACKGROUND_COLOR);
	return color;
}


static rgb_color
list_text(const BView* owner)
{
	if (owner->ViewUIColor() == B_LIST_BACKGROUND_COLOR)
		return ui_color(B_LIST_ITEM_TEXT_COLOR);
	return ui_color(B_PANEL_TEXT_COLOR);
}


// A column that can be glass keeps the alpha of what it draws, for the
// blur behind it (docs/LIBR5.md, "Window effects"); over the panel colour
// that it fills without glass this looks the same as B_OP_OVER.
static void
text_mode(BView* owner)
{
	if (owner->ViewColor() == B_TRANSPARENT_COLOR) {
		owner->SetDrawingMode(B_OP_ALPHA);
		owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		return;
	}
	owner->SetDrawingMode(B_OP_OVER);
}


// The baseline that centres one line of `font` between top and bottom.
static float
baseline(const BFont& font, float top, float bottom)
{
	font_height height;
	font.GetHeight(&height);
	return roundf((top + bottom + height.ascent - height.descent) / 2);
}


static BBitmap*
copy_bitmap(const BBitmap* bitmap)
{
	if (bitmap == NULL || !bitmap->IsValid())
		return NULL;
	BBitmap* copy = new(std::nothrow) BBitmap(bitmap->Bounds(), 0,
		bitmap->ColorSpace());
	if (copy == NULL || !copy->IsValid()) {
		delete copy;
		return NULL;
	}
	memcpy(copy->Bits(), bitmap->Bits(), bitmap->BitsLength());
	return copy;
}


// #pragma mark - BSourceListItem


BSourceListItem::BSourceListItem(const char* label, const char* id,
	const BBitmap* icon, source_list_item_kind kind)
	:
	BListItem(),
	fLabel(label),
	fId(id),
	fIcon(copy_bitmap(icon)),
	fCount(-1),
	fKind(kind),
	fEmphasized(false),
	fOwner(NULL)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


BSourceListItem::BSourceListItem(BMessage* archive)
	:
	BListItem(archive),
	fIcon(NULL),
	fCount(-1),
	fKind(B_SOURCE_LIST_ROW),
	fEmphasized(false),
	fOwner(NULL)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (archive == NULL)
		return;
	const char* text = NULL;
	if (archive->FindString("r5:label", &text) == B_OK)
		fLabel = text;
	if (archive->FindString("r5:id", &text) == B_OK)
		fId = text;
	int32 kind = archive->GetInt32("r5:kind", B_SOURCE_LIST_ROW);
	if (kind >= B_SOURCE_LIST_ROW && kind <= B_SOURCE_LIST_HEADING)
		fKind = (source_list_item_kind)kind;
	// FindInt32() sets 0 before it looks; no count is -1.
	fCount = archive->GetInt32("r5:count", -1);
	fEmphasized = archive->GetBool("r5:emphasized", false);
	BMessage icon;
	if (archive->FindMessage("r5:icon", &icon) == B_OK)
		fIcon = dynamic_cast<BBitmap*>(BBitmap::Instantiate(&icon));
}


BSourceListItem::~BSourceListItem()
{
	delete fIcon;
}


BArchivable*
BSourceListItem::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kItemClassName))
		return NULL;
	return new(std::nothrow) BSourceListItem(archive);
}


status_t
BSourceListItem::Archive(BMessage* archive, bool deep) const
{
	status_t status = BListItem::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kItemClassName) != B_OK)
		status = archive->AddString("class", kItemClassName);
	if (status == B_OK)
		status = archive->AddString("r5:label", fLabel);
	if (status == B_OK)
		status = archive->AddString("r5:id", fId);
	if (status == B_OK)
		status = archive->AddInt32("r5:kind", (int32)fKind);
	if (status == B_OK)
		status = archive->AddInt32("r5:count", fCount);
	if (status == B_OK)
		status = archive->AddBool("r5:emphasized", fEmphasized);
	if (status == B_OK && fIcon != NULL) {
		BMessage icon;
		if (fIcon->Archive(&icon) == B_OK)
			status = archive->AddMessage("r5:icon", &icon);
	}
	return status;
}


void
BSourceListItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);
	fOwner = owner;
	float u = unit();
	float size = be_plain_font->Size();
	switch (fKind) {
		case B_SOURCE_LIST_GROUP:
			// padding 6 above and 3 below one line of bold text
			SetHeight(roundf(6 * u) + line_height(size) + roundf(3 * u));
			break;
		case B_SOURCE_LIST_HEADING:
			// padding 12 above and 3 below one line of 11 point text
			SetHeight(roundf(12 * u) + line_height(size * 11 / 12)
				+ roundf(3 * u));
			break;
		default:
			SetHeight(roundf(24 * u));
			break;
	}
}


void
BSourceListItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	(void)complete;
	owner->PushState();
	BSourceListView* list = dynamic_cast<BSourceListView*>(owner);
	owner->SetLowColor(list_background(owner));
	if (list != NULL && list->_IsGlass()) {
		// The blur behind the column is the background.
		text_mode(owner);
	} else {
		owner->SetDrawingMode(B_OP_COPY);
		owner->FillRect(frame, B_SOLID_LOW);
	}
	float u = unit();
	switch (fKind) {
		case B_SOURCE_LIST_GROUP:
			_DrawGroup(owner, frame, u);
			break;
		case B_SOURCE_LIST_HEADING:
			_DrawHeading(owner, frame, u);
			break;
		default:
			_DrawRow(owner, frame, u);
			break;
	}
	owner->PopState();
}


void
BSourceListItem::_DrawRow(BView* owner, BRect frame, float u)
{
	rgb_color background = list_background(owner);
	rgb_color text = list_text(owner);
	rgb_color quiet = mix_color(background, text, 150);
	bool selected = IsSelected();
	if (selected) {
		// The selection is the accent (B_STATUS_BAR_COLOR, as BSidebar
		// and BCardStrip use it) with white text; under R5 Modern a pill 6
		// in from the sides with corners of 6.
		owner->SetHighColor(ui_color(B_STATUS_BAR_COLOR));
		if (r5ui_modern_controls()) {
			BRect pill = frame.InsetByCopy(roundf(6 * u), 0);
			owner->FillRoundRect(pill, roundf(6 * u), roundf(6 * u));
		} else
			owner->FillRect(frame);
		text = make_color(255, 255, 255);
		quiet = text;
	}
	owner->SetLowColor(selected ? ui_color(B_STATUS_BAR_COLOR) : background);

	float left = frame.left + roundf(24 * u);
	float side = roundf(16 * u);
	if (fIcon != NULL) {
		float top = roundf((frame.top + frame.bottom - side) / 2);
		owner->SetDrawingMode(B_OP_ALPHA);
		owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		owner->DrawBitmap(fIcon, BPoint(floorf(left), top));
		text_mode(owner);
	}
	float textLeft = left + side + roundf(6 * u);
	float right = frame.right - roundf(10 * u);

	BFont font(be_plain_font);
	if (fEmphasized)
		font.SetFace(B_BOLD_FACE);
	text_mode(owner);
	if (fCount >= 0) {
		BFont small(font);
		small.SetSize(be_plain_font->Size() * 11 / 12);
		BString number;
		number << fCount;
		float width = small.StringWidth(number.String());
		owner->SetFont(&small);
		owner->SetHighColor(fEmphasized ? text : quiet);
		owner->DrawString(number.String(),
			BPoint(right - width, baseline(small, frame.top, frame.bottom)));
		right -= width + roundf(6 * u);
	}
	BString label(fLabel);
	font.TruncateString(&label, B_TRUNCATE_END, std::max(0.0f, right - textLeft));
	owner->SetFont(&font);
	owner->SetHighColor(text);
	owner->DrawString(label.String(),
		BPoint(textLeft, baseline(font, frame.top, frame.bottom)));
}


void
BSourceListItem::_DrawGroup(BView* owner, BRect frame, float u)
{
	rgb_color text = list_text(owner);
	float size = be_plain_font->Size();
	BRect line(frame.left, frame.top + roundf(6 * u), frame.right,
		frame.top + roundf(6 * u) + line_height(size) - 1);

	// The triangle: 8 wide and 5 high pointing down when unfolded, turned
	// to point right when folded, 3 from either side, at 8 from the left.
	float x = frame.left + roundf(8 * u) + roundf(3 * u);
	float middle = (line.top + line.bottom) / 2;
	owner->SetHighColor(text);
	text_mode(owner);
	BPoint points[3];
	if (IsExpanded()) {
		float top = roundf(middle - 2.5f * u);
		points[0] = BPoint(x, top);
		points[1] = BPoint(x + 8 * u, top);
		points[2] = BPoint(x + 4 * u, top + 5 * u);
	} else {
		float left = x + 1.5f * u;
		points[0] = BPoint(left, middle - 4 * u);
		points[1] = BPoint(left + 5 * u, middle);
		points[2] = BPoint(left, middle + 4 * u);
	}
	owner->SetDrawingMode(B_OP_ALPHA);
	owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	owner->FillTriangle(points[0], points[1], points[2]);
	text_mode(owner);

	BFont font(be_plain_font);
	font.SetFace(B_BOLD_FACE);
	float textLeft = x + roundf(8 * u) + roundf(3 * u) + roundf(4 * u);
	BString label(fLabel);
	font.TruncateString(&label, B_TRUNCATE_END,
		std::max(0.0f, frame.right - roundf(10 * u) - textLeft));
	owner->SetFont(&font);
	owner->SetLowColor(list_background(owner));
	owner->DrawString(label.String(),
		BPoint(textLeft, baseline(font, line.top, line.bottom)));
}


void
BSourceListItem::_DrawHeading(BView* owner, BRect frame, float u)
{
	rgb_color background = list_background(owner);
	rgb_color quiet = mix_color(background, list_text(owner), 150);
	BFont font(be_plain_font);
	font.SetFace(B_BOLD_FACE);
	font.SetSize(be_plain_font->Size() * 11 / 12);
	float top = frame.top + roundf(12 * u);
	float bottom = top + line_height(font.Size()) - 1;
	float left = frame.left + roundf(8 * u);
	BString label(fLabel);
	font.TruncateString(&label, B_TRUNCATE_END,
		std::max(0.0f, frame.right - roundf(10 * u) - left));
	owner->SetFont(&font);
	owner->SetHighColor(quiet);
	owner->SetLowColor(background);
	text_mode(owner);
	owner->DrawString(label.String(), BPoint(left, baseline(font, top, bottom)));
}


source_list_item_kind
BSourceListItem::Kind() const
{
	return fKind;
}


const char*
BSourceListItem::Id() const
{
	return fId.String();
}


void
BSourceListItem::SetLabel(const char* label)
{
	if (fLabel == label)
		return;
	fLabel = label;
	_Changed();
}


const char*
BSourceListItem::Label() const
{
	return fLabel.String();
}


void
BSourceListItem::SetIcon(const BBitmap* icon)
{
	delete fIcon;
	fIcon = copy_bitmap(icon);
	_Changed();
}


const BBitmap*
BSourceListItem::Icon() const
{
	return fIcon;
}


void
BSourceListItem::SetCount(int32 count)
{
	if (count < 0)
		count = -1;
	if (fCount == count)
		return;
	fCount = count;
	_Changed();
}


int32
BSourceListItem::Count() const
{
	return fCount;
}


void
BSourceListItem::SetEmphasized(bool emphasized)
{
	if (fEmphasized == emphasized)
		return;
	fEmphasized = emphasized;
	_Changed();
}


bool
BSourceListItem::IsEmphasized() const
{
	return fEmphasized;
}


void
BSourceListItem::_Changed()
{
	BListView* list = dynamic_cast<BListView*>(fOwner);
	if (list == NULL || list->Window() == NULL)
		return;
	int32 index = list->IndexOf(this);
	if (index >= 0)
		list->InvalidateItem(index);
}


void BSourceListItem::_ReservedSourceListItem1() {}
void BSourceListItem::_ReservedSourceListItem2() {}
void BSourceListItem::_ReservedSourceListItem3() {}
void BSourceListItem::_ReservedSourceListItem4() {}


// #pragma mark - BSourceListView


BSourceListView::BSourceListView(const char* name)
	:
	BOutlineListView(name, B_SINGLE_SELECTION_LIST,
		B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


BSourceListView::BSourceListView(BMessage* archive)
	:
	BOutlineListView(archive)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


BSourceListView::~BSourceListView()
{
}


BArchivable*
BSourceListView::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kListClassName))
		return NULL;
	return new(std::nothrow) BSourceListView(archive);
}


status_t
BSourceListView::Archive(BMessage* archive, bool deep) const
{
	status_t status = BOutlineListView::Archive(archive, deep);
	if (status != B_OK)
		return status;
	if (archive->ReplaceString("class", kListClassName) != B_OK)
		status = archive->AddString("class", kListClassName);
	return status;
}


void
BSourceListView::AttachedToWindow()
{
	BOutlineListView::AttachedToWindow();
	SetFont(be_plain_font);
	_UpdateGlass();
}


void
BSourceListView::Draw(BRect updateRect)
{
	// A transparent view colour is for glass. Without the frosted effect
	// the column is the panel, also below the last row.
	if (ViewColor() == B_TRANSPARENT_COLOR && !_IsGlass()) {
		SetLowColor(ui_color(B_PANEL_BACKGROUND_COLOR));
		FillRect(updateRect, B_SOLID_LOW);
	}
	BOutlineListView::Draw(updateRect);
}


void
BSourceListView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_FONTS_UPDATED:
			// BListView::SetFont() asks every item for its new height.
			SetFont(be_plain_font);
			Invalidate();
			break;
		case B_COLORS_UPDATED:
			Invalidate();
			BOutlineListView::MessageReceived(message);
			break;
		case B_WINDOW_EFFECTS_CHANGED:
			_UpdateGlass();
			break;
		default:
			BOutlineListView::MessageReceived(message);
			break;
	}
}


void
BSourceListView::MouseDown(BPoint where)
{
	int32 index = IndexOf(where);
	BSourceListItem* item = _ItemAt(index);
	if (item == NULL) {
		BOutlineListView::MouseDown(where);
		return;
	}
	switch (item->Kind()) {
		case B_SOURCE_LIST_GROUP:
			if (item->IsExpanded())
				Collapse(item);
			else
				Expand(item);
			return;
		case B_SOURCE_LIST_HEADING:
			return;
		default:
			BOutlineListView::MouseDown(where);
			return;
	}
}


void
BSourceListView::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes == 1) {
		int32 selected = CurrentSelection();
		BSourceListItem* item = _ItemAt(selected);
		switch (bytes[0]) {
			case B_UP_ARROW:
			case B_DOWN_ARROW:
			{
				int32 next = _NextRow(selected,
					bytes[0] == B_UP_ARROW ? -1 : 1);
				if (next >= 0) {
					Select(next);
					ScrollToSelection();
				}
				return;
			}
			case B_LEFT_ARROW:
			{
				// Fold the group of the selected row; the row is hidden,
				// so nothing stays selected.
				BListItem* group = item != NULL ? Superitem(item) : NULL;
				if (group != NULL) {
					DeselectAll();
					Collapse(group);
				}
				return;
			}
			case B_RIGHT_ARROW:
				return;
		}
	}
	BOutlineListView::KeyDown(bytes, numBytes);
}


BSourceListItem*
BSourceListView::ItemForId(const char* id) const
{
	if (id == NULL)
		return NULL;
	int32 count = FullListCountItems();
	for (int32 index = 0; index < count; index++) {
		BSourceListItem* item
			= dynamic_cast<BSourceListItem*>(FullListItemAt(index));
		if (item != NULL && strcmp(item->Id(), id) == 0)
			return item;
	}
	return NULL;
}


bool
BSourceListView::SelectId(const char* id)
{
	BSourceListItem* item = ItemForId(id);
	if (item == NULL || item->Kind() != B_SOURCE_LIST_ROW)
		return false;
	BListItem* group = Superitem(item);
	if (group != NULL && !group->IsExpanded())
		Expand(group);
	int32 index = IndexOf(item);
	if (index < 0)
		return false;
	// Without the message: the caller chose the row itself.
	BMessage* message = SelectionMessage() != NULL
		? new(std::nothrow) BMessage(*SelectionMessage()) : NULL;
	SetSelectionMessage(NULL);
	Select(index);
	SetSelectionMessage(message);
	ScrollToSelection();
	return true;
}


const char*
BSourceListView::SelectedId() const
{
	BSourceListItem* item = _ItemAt(CurrentSelection());
	if (item == NULL || item->Kind() != B_SOURCE_LIST_ROW)
		return NULL;
	return item->Id();
}


float
BSourceListView::IconSize() const
{
	return roundf(16 * unit());
}


void
BSourceListView::DrawLatch(BRect itemRect, int32 level, bool collapsed,
	bool highlighted, bool misTracked)
{
	// A group draws its own triangle (BSourceListItem::_DrawGroup()).
	(void)itemRect;
	(void)level;
	(void)collapsed;
	(void)highlighted;
	(void)misTracked;
}


void
BSourceListView::DrawItem(BListItem* item, BRect itemRect, bool complete)
{
	// The whole width: no room for the outline list's latch.
	if (item != NULL)
		item->DrawItem(this, itemRect, complete);
}


BSourceListItem*
BSourceListView::_ItemAt(int32 index) const
{
	if (index < 0)
		return NULL;
	return dynamic_cast<BSourceListItem*>(ItemAt(index));
}


int32
BSourceListView::_NextRow(int32 from, int32 step) const
{
	int32 count = CountItems();
	int32 index = from < 0 ? (step > 0 ? -1 : count) : from;
	for (index += step; index >= 0 && index < count; index += step) {
		BSourceListItem* item = _ItemAt(index);
		if (item != NULL && item->Kind() == B_SOURCE_LIST_ROW)
			return index;
	}
	return -1;
}


bool
BSourceListView::_IsGlass() const
{
	return _reserved[0] != 0 && ViewColor() == B_TRANSPARENT_COLOR;
}


void
BSourceListView::_UpdateGlass()
{
	bool glass = window_effects_active()
		&& (window_effects() & B_WINDOW_FROSTED_GLASS) != 0;
	_reserved[0] = glass ? 1 : 0;
	Invalidate();
}


void BSourceListView::_ReservedSourceListView1() {}
void BSourceListView::_ReservedSourceListView2() {}
void BSourceListView::_ReservedSourceListView3() {}
void BSourceListView::_ReservedSourceListView4() {}


}	// namespace BAppearanceKit
