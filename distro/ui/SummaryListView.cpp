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


#include "SummaryListView.h"

#include "R5ModernStyle.h"
#include "R5UI.h"
#include "Themes.h"

#include <Bitmap.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <R5Icons.h>
#include <Window.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>


namespace BAppearanceKit {


// Sizes are u * n: the mockup's pixels at the default font size of 12
// (docs/design/mail-mockup/sendan.html, the message list).
static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


// One line of text at the mockup's line height of 1.35.
static float
line_height(float fontSize)
{
	return roundf(fontSize * 1.35f);
}


static float
baseline(const BFont& font, float top, float bottom)
{
	font_height height;
	font.GetHeight(&height);
	return roundf((top + bottom + height.ascent - height.descent) / 2);
}


static void
half_alpha(uint8* pixel, void*)
{
	pixel[3] = pixel[3] / 2;
}


// A copy at half strength (the mockup's opacity .5 for a read message).
static BBitmap*
faded_copy(const BBitmap* bitmap)
{
	if (bitmap != NULL && bitmap->ColorSpace() != B_RGBA32)
		return r5_bitmap_copy(bitmap);
	return r5_bitmap_copy_changed(bitmap, half_alpha, NULL);
}


static void
draw_icon(BView* owner, const BBitmap* icon, BPoint where)
{
	if (icon == NULL)
		return;
	owner->PushState();
	owner->SetDrawingMode(B_OP_ALPHA);
	owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	owner->DrawBitmap(icon, BPoint(floorf(where.x), floorf(where.y)));
	owner->PopState();
}


struct colors {
	rgb_color	background;
	rgb_color	text;
	rgb_color	quiet;
	rgb_color	line;
	rgb_color	hot;
	rgb_color	accent;
};


static colors
list_colors()
{
	colors result;
	result.background = ui_color(B_LIST_BACKGROUND_COLOR);
	result.text = ui_color(B_LIST_ITEM_TEXT_COLOR);
	// The stand-ins for the mockup's --muted, --line and --hot, as
	// BSidebar mixes them.
	result.quiet = mix_color(result.background, result.text, 150);
	result.line = mix_color(result.background, result.text, 24);
	result.accent = ui_color(B_STATUS_BAR_COLOR);
	result.hot = mix_color(result.background, result.accent, 28);
	return result;
}


// #pragma mark - BSummaryListItem


BSummaryListItem::BSummaryListItem(const char* title, const char* summary,
	const char* detail, const BBitmap* icon)
	:
	BListItem(),
	fTitle(title),
	fSummary(summary),
	fDetail(detail),
	fIcon(r5_bitmap_copy(icon)),
	fFaded(NULL),
	fMarkCount(0),
	fCount(-1),
	fData(NULL),
	fOwner(NULL),
	fDimmed(false),
	fEmphasized(false)
{
	for (int32 index = 0; index < 4; index++) {
		fMarks[index] = NULL;
		_reserved[index] = 0;
	}
}


BSummaryListItem::~BSummaryListItem()
{
	delete _MatchText();
	delete fIcon;
	delete fFaded;
	for (int32 index = 0; index < fMarkCount; index++)
		delete fMarks[index];
}


void
BSummaryListItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);
	fOwner = owner;
	BSummaryListView* list = dynamic_cast<BSummaryListView*>(owner);
	float u = unit();
	float line = line_height(be_plain_font->Size());
	// Padding 5 above and below two lines, or 2 round one; then the
	// 1 pixel line under the row.
	if (list != NULL && list->RowLayout() == B_SUMMARY_ONE_LINE)
		SetHeight(std::max(roundf(30 * u), line + 1));
	else if (list != NULL && list->RowLayout() == B_SUMMARY_COMPACT)
		SetHeight(roundf(2 * u) * 2 + line + 1);
	else
		SetHeight(roundf(5 * u) * 2 + line * 2 + 1);
}


void
BSummaryListItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	(void)complete;
	BSummaryListView* list = dynamic_cast<BSummaryListView*>(owner);
	if (list != NULL && list->RowLayout() == B_SUMMARY_ONE_LINE) {
		_DrawOneLine(owner, frame);
		return;
	}
	bool compact = list != NULL && list->RowLayout() == B_SUMMARY_COMPACT;
	int32 index = list != NULL ? list->IndexOf(this) : -1;
	bool hot = list != NULL && index >= 0 && index == list->fHoverRow;
	bool selected = IsSelected();
	colors palette = list_colors();
	float u = unit();
	float size = be_plain_font->Size();
	float line = line_height(size);

	owner->PushState();
	owner->SetDrawingMode(B_OP_COPY);
	rgb_color fill = selected ? palette.accent
		: hot ? palette.hot : palette.background;
	owner->SetHighColor(fill);
	owner->FillRect(frame);
	owner->SetHighColor(palette.line);
	owner->StrokeLine(BPoint(frame.left, frame.bottom),
		BPoint(frame.right, frame.bottom));
	owner->SetLowColor(fill);
	owner->SetDrawingMode(B_OP_OVER);

	rgb_color text = selected ? make_color(255, 255, 255) : palette.text;
	rgb_color quiet = selected ? mix_color(palette.accent, text, 217)
		: palette.quiet;

	// A row in a conversation sits one step in; the first row of a
	// conversation has the triangle in the margin.
	float indent = OutlineLevel() > 0 ? roundf(14 * u) : 0;
	float iconLeft = frame.left + roundf(7 * u) + indent;
	float iconTop = frame.top + roundf((compact ? 3 : 7) * u);
	const BBitmap* icon = fDimmed ? fFaded : fIcon;
	draw_icon(owner, icon, BPoint(iconLeft, iconTop));
	if (list != NULL && list->CountItemsUnder(this, true) > 0) {
		BRect latch = list->LatchRect(frame, OutlineLevel());
		float middle = roundf(iconTop + 8 * u);
		owner->SetHighColor(quiet);
		owner->SetDrawingMode(B_OP_ALPHA);
		owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		if (IsExpanded()) {
			owner->FillTriangle(BPoint(latch.left, middle - 2 * u),
				BPoint(latch.right, middle - 2 * u),
				BPoint((latch.left + latch.right) / 2, middle + 2 * u));
		} else {
			owner->FillTriangle(BPoint(latch.left + u, middle - 3 * u),
				BPoint(latch.right - u, middle),
				BPoint(latch.left + u, middle + 3 * u));
		}
		owner->SetDrawingMode(B_OP_OVER);
	}

	BFont plain(be_plain_font);
	BFont strong(be_plain_font);
	if (fEmphasized)
		strong.SetFace(B_BOLD_FACE);
	BFont small(be_plain_font);
	small.SetSize(size * 11 / 12);

	float left = frame.left + roundf((compact ? 28 : 30) * u) + indent;
	float right = frame.right - roundf((compact ? 6 : 8) * u);
	BRect first, second;
	if (compact) {
		first = BRect(left, frame.top + roundf(2 * u), right,
			frame.top + roundf(2 * u) + line - 1);
		second = first;
	} else {
		first = BRect(left, frame.top + roundf(5 * u), right,
			frame.top + roundf(5 * u) + line - 1);
		second = first.OffsetByCopy(0, line);
	}

	// The marks and the badge, at the right of the summary.
	float side = roundf(16 * u);
	float summaryRight = second.right;
	float detailWidth = compact ? roundf(58 * u) : 0;
	if (compact)
		summaryRight -= detailWidth + roundf(6 * u);
	if (fCount >= 0) {
		BString number;
		number << fCount;
		float height = line - roundf(2 * u);
		float width = std::max(height, small.StringWidth(number.String()) + roundf(10 * u));
		BRect badge(summaryRight - width + 1, 0, summaryRight, height - 1);
		badge.OffsetTo(badge.left, roundf((second.top + second.bottom - height) / 2));
		owner->SetHighColor(selected ? make_color(255, 255, 255) : palette.accent);
		owner->SetDrawingMode(B_OP_ALPHA);
		owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		owner->FillRoundRect(badge, height / 2, height / 2);
		owner->SetDrawingMode(B_OP_OVER);
		owner->SetFont(&small);
		owner->SetHighColor(selected ? palette.accent : make_color(255, 255, 255));
		owner->SetLowColor(selected ? make_color(255, 255, 255) : palette.accent);
		owner->DrawString(number.String(), BPoint(
			roundf((badge.left + badge.right - small.StringWidth(number.String())) / 2),
			baseline(small, badge.top, badge.bottom)));
		owner->SetLowColor(fill);
		summaryRight = badge.left - roundf(6 * u);
	}
	for (int32 mark = fMarkCount - 1; mark >= 0; mark--) {
		draw_icon(owner, fMarks[mark], BPoint(summaryRight - side + 1,
			roundf((second.top + second.bottom - side) / 2)));
		summaryRight -= side + roundf(2 * u);
	}

	// The detail, or the hover buttons in its place.
	float titleRight = first.right;
	if (hot && list->CountHoverActions() > 0) {
		BRect button = list->_ActionFrame(frame, 0);
		list->_DrawActions(this, frame);
		titleRight = button.left - roundf(8 * u);
		if (compact)
			summaryRight = std::min(summaryRight, button.left - roundf(6 * u));
	} else if (fDetail.Length() > 0) {
		BString detail(fDetail);
		float width = compact ? detailWidth : small.StringWidth(detail.String());
		small.TruncateString(&detail, B_TRUNCATE_END, width);
		owner->SetFont(&small);
		owner->SetHighColor(quiet);
		float detailLeft = first.right - small.StringWidth(detail.String()) + 1;
		owner->DrawString(detail.String(), BPoint(detailLeft,
			baseline(plain, first.top, first.bottom)));
		if (!compact)
			titleRight = detailLeft - roundf(8 * u);
	}

	float titleWidth = compact ? roundf(110 * u) : titleRight - first.left;
	BString title(fTitle);
	strong.TruncateString(&title, B_TRUNCATE_END, std::max(0.0f, titleWidth));
	owner->SetFont(&strong);
	owner->SetHighColor(text);
	_DrawMatches(owner, strong, title, BPoint(first.left,
		baseline(strong, first.top, first.bottom)), first.top, first.bottom,
		IsSelected());
	owner->SetHighColor(text);
	owner->DrawString(title.String(),
		BPoint(first.left, baseline(strong, first.top, first.bottom)));

	float summaryLeft = compact ? first.left + roundf(110 * u) + roundf(6 * u)
		: second.left;
	BString summary(fSummary);
	summary.ReplaceAll('\n', ' ');
	strong.TruncateString(&summary, B_TRUNCATE_END,
		std::max(0.0f, summaryRight - summaryLeft));
	_DrawMatches(owner, strong, summary, BPoint(summaryLeft,
		baseline(strong, second.top, second.bottom)), second.top,
		second.bottom, IsSelected());
	owner->SetHighColor(text);
	owner->DrawString(summary.String(),
		BPoint(summaryLeft, baseline(strong, second.top, second.bottom)));
	owner->PopState();
}


void
BSummaryListItem::_DrawOneLine(BView* owner, BRect frame)
{
	const bool selected = IsSelected();
	const colors palette = list_colors();
	const float u = unit();

	owner->PushState();
	owner->SetDrawingMode(B_OP_COPY);
	const rgb_color fill = selected ? palette.accent : palette.background;
	owner->SetHighColor(fill);
	owner->FillRect(frame);
	owner->SetLowColor(fill);
	owner->SetDrawingMode(B_OP_OVER);

	rgb_color text = selected ? make_color(255, 255, 255) : palette.text;
	rgb_color quiet = selected ? mix_color(palette.accent, text, 217)
		: palette.quiet;
	if (!IsEnabled()) {
		text = mix_color(fill, text, 110);
		quiet = text;
	}

	const float side = roundf(16 * u);
	float left = frame.left + roundf(12 * u);
	const float right = frame.right - roundf(12 * u);
	const BBitmap* icon = fDimmed ? fFaded : fIcon;
	draw_icon(owner, icon, BPoint(left,
		roundf((frame.top + frame.bottom - side) / 2)));
	left += side + roundf(9 * u);

	const BFont font(be_plain_font);
	owner->SetFont(&font);
	const float y = baseline(font, frame.top, frame.bottom);
	float titleRight = right;
	if (fDetail.Length() > 0) {
		// The title is what people look for, so it keeps the larger part.
		BString detail(fDetail);
		font.TruncateString(&detail, B_TRUNCATE_END, (right - left) / 2);
		const float detailLeft = right - font.StringWidth(detail.String()) + 1;
		owner->SetHighColor(quiet);
		owner->DrawString(detail.String(), BPoint(detailLeft, y));
		titleRight = detailLeft - roundf(8 * u);
	}
	BString title(fTitle);
	font.TruncateString(&title, B_TRUNCATE_END,
		std::max(0.0f, titleRight - left));
	owner->SetHighColor(text);
	owner->DrawString(title.String(), BPoint(left, y));
	owner->PopState();
}


void
BSummaryListItem::SetTitle(const char* title)
{
	fTitle = title;
	_Changed();
}


const char*
BSummaryListItem::Title() const
{
	return fTitle.String();
}


void
BSummaryListItem::SetSummary(const char* summary)
{
	fSummary = summary;
	_Changed();
}


const char*
BSummaryListItem::Summary() const
{
	return fSummary.String();
}


void
BSummaryListItem::SetDetail(const char* detail)
{
	fDetail = detail;
	_Changed();
}


const char*
BSummaryListItem::Detail() const
{
	return fDetail.String();
}


void
BSummaryListItem::SetIcon(const BBitmap* icon)
{
	delete fIcon;
	delete fFaded;
	fIcon = r5_bitmap_copy(icon);
	fFaded = faded_copy(icon);
	_Changed();
}


const BBitmap*
BSummaryListItem::Icon() const
{
	return fIcon;
}


void
BSummaryListItem::SetIconDimmed(bool dimmed)
{
	if (fDimmed == dimmed)
		return;
	fDimmed = dimmed;
	if (fDimmed && fFaded == NULL)
		fFaded = faded_copy(fIcon);
	_Changed();
}


bool
BSummaryListItem::IsIconDimmed() const
{
	return fDimmed;
}


void
BSummaryListItem::SetEmphasized(bool emphasized)
{
	if (fEmphasized == emphasized)
		return;
	fEmphasized = emphasized;
	_Changed();
}


bool
BSummaryListItem::IsEmphasized() const
{
	return fEmphasized;
}


void
BSummaryListItem::SetCount(int32 count)
{
	fCount = count < 0 ? -1 : count;
	_Changed();
}


int32
BSummaryListItem::Count() const
{
	return fCount;
}


void
BSummaryListItem::SetMarks(const BBitmap* const* marks, int32 count)
{
	for (int32 index = 0; index < fMarkCount; index++) {
		delete fMarks[index];
		fMarks[index] = NULL;
	}
	fMarkCount = 0;
	for (int32 index = 0; marks != NULL && index < count && index < 4;
			index++) {
		BBitmap* copy = r5_bitmap_copy(marks[index]);
		if (copy != NULL)
			fMarks[fMarkCount++] = copy;
	}
	_Changed();
}


int32
BSummaryListItem::CountMarks() const
{
	return fMarkCount;
}


void
BSummaryListItem::SetData(void* data)
{
	fData = data;
}


void*
BSummaryListItem::Data() const
{
	return fData;
}


void
BSummaryListItem::SetMatch(const char* text)
{
	BString* match = _MatchText();
	if (text == NULL || text[0] == '\0') {
		if (match == NULL)
			return;
		delete match;
		match = NULL;
	} else if (match == NULL) {
		match = new(std::nothrow) BString(text);
	} else if (*match == text)
		return;
	else
		*match = text;
	// The pointer lives in the reserved words, so the class keeps its size.
	memcpy(_reserved, &match, sizeof(match));
	_Changed();
}


const char*
BSummaryListItem::Match() const
{
	BString* match = _MatchText();
	return match != NULL ? match->String() : NULL;
}


BString*
BSummaryListItem::_MatchText() const
{
	BString* match;
	memcpy(&match, _reserved, sizeof(match));
	return match;
}


void
BSummaryListItem::_DrawMatches(BView* owner, const BFont& font,
	const BString& drawn, BPoint start, float top, float bottom,
	bool selected)
{
	BString* match = _MatchText();
	if (match == NULL || match->Length() == 0)
		return;
	// the shared marks (R5UI.h): a plate in the theme's tab colour mixed
	// into the row's own colour, a light one on the selected row
	// the plates stay inside their line of the row, as before
	owner->PushState();
	owner->ClipToRect(BRect(owner->Bounds().left, top, owner->Bounds().right, bottom));
	r5_draw_text_matches(owner, font, drawn.String(), start, match->String(),
		owner->LowColor(), selected);
	owner->PopState();
	owner->SetDrawingMode(B_OP_OVER);
}


void
BSummaryListItem::_Changed()
{
	BListView* list = dynamic_cast<BListView*>(fOwner);
	if (list == NULL || list->Window() == NULL)
		return;
	int32 index = list->IndexOf(this);
	if (index >= 0)
		list->InvalidateItem(index);
}


void BSummaryListItem::_ReservedSummaryListItem1() {}
void BSummaryListItem::_ReservedSummaryListItem2() {}
void BSummaryListItem::_ReservedSummaryListItem3() {}
void BSummaryListItem::_ReservedSummaryListItem4() {}


// #pragma mark - BSummaryListView


struct BSummaryListView::Action {
	BMessage*	message;
	BBitmap*	icon;
	BBitmap*	alternateIcon;
	BString		toolTip;
	BString		alternateTip;
	bool		enabled;

	~Action()
	{
		delete message;
		delete icon;
		delete alternateIcon;
	}
};


BSummaryListView::BSummaryListView(const char* name, list_view_type type)
	:
	BOutlineListView(name, type,
		B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE),
	fActions(4),
	fLayout(B_SUMMARY_TWO_LINES),
	fHoverRow(-1),
	fHoverAction(-1)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	SetViewUIColor(B_LIST_BACKGROUND_COLOR);
}


BSummaryListView::~BSummaryListView()
{
}


void
BSummaryListView::SetRowLayout(summary_list_layout layout)
{
	if (fLayout == layout)
		return;
	fLayout = layout;
	// BListView::SetFont() asks every row for its height again.
	SetFont(be_plain_font);
	Invalidate();
}


summary_list_layout
BSummaryListView::RowLayout() const
{
	return fLayout;
}


int32
BSummaryListView::AddHoverAction(BMessage* message, const BBitmap* icon,
	const char* toolTip, const BBitmap* alternateIcon,
	const char* alternateTip)
{
	Action* action = new(std::nothrow) Action;
	if (action == NULL) {
		delete message;
		return -1;
	}
	action->message = message;
	action->icon = r5_bitmap_copy(icon);
	action->alternateIcon = r5_bitmap_copy(alternateIcon);
	action->toolTip = toolTip;
	action->alternateTip = alternateTip;
	action->enabled = true;
	if (!fActions.AddItem(action)) {
		delete action;
		return -1;
	}
	return fActions.CountItems() - 1;
}


void
BSummaryListView::SetHoverActionEnabled(int32 index, bool enabled)
{
	Action* action = fActions.ItemAt(index);
	if (action == NULL || action->enabled == enabled)
		return;
	action->enabled = enabled;
	if (fHoverRow >= 0)
		InvalidateItem(fHoverRow);
}


int32
BSummaryListView::CountHoverActions() const
{
	return fActions.CountItems();
}


float
BSummaryListView::IconSize() const
{
	return roundf(16 * unit());
}


void
BSummaryListView::GetColumnWidths(float width, float* title, float* summary,
	float* detail) const
{
	float u = unit();
	float titleWidth = roundf(28 * u) + roundf(110 * u) + roundf(3 * u);
	float detailWidth = roundf(3 * u) + roundf(58 * u) + roundf(6 * u);
	if (title != NULL)
		*title = titleWidth;
	if (detail != NULL)
		*detail = detailWidth;
	if (summary != NULL)
		*summary = std::max(0.0f, width - titleWidth - detailWidth);
}


void
BSummaryListView::AttachedToWindow()
{
	BOutlineListView::AttachedToWindow();
	SetFont(be_plain_font);
}


void
BSummaryListView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_FONTS_UPDATED:
			SetFont(be_plain_font);
			Invalidate();
			break;
		case B_COLORS_UPDATED:
			Invalidate();
			BOutlineListView::MessageReceived(message);
			break;
		default:
			BOutlineListView::MessageReceived(message);
			break;
	}
}


void
BSummaryListView::MouseDown(BPoint where)
{
	int32 row = -1;
	int32 index = _ActionAt(where, &row);
	if (index >= 0) {
		Action* action = fActions.ItemAt(index);
		if (action->enabled && action->message != NULL) {
			BMessage copy(*action->message);
			copy.AddInt32("index", row);
			Invoke(&copy);
		}
		return;
	}
	BOutlineListView::MouseDown(where);
}


void
BSummaryListView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	int32 row = -1;
	int32 action = -1;
	if (transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW
		&& dragMessage == NULL) {
		action = _ActionAt(where, &row);
		row = IndexOf(where);
	}
	_SetHover(row, action);
	BOutlineListView::MouseMoved(where, transit, dragMessage);
}


void
BSummaryListView::DrawLatch(BRect itemRect, int32 level, bool collapsed,
	bool highlighted, bool misTracked)
{
	// The first row of a conversation draws its own triangle.
	(void)itemRect;
	(void)level;
	(void)collapsed;
	(void)highlighted;
	(void)misTracked;
}


void
BSummaryListView::DrawItem(BListItem* item, BRect itemRect, bool complete)
{
	if (item != NULL)
		item->DrawItem(this, itemRect, complete);
}


BRect
BSummaryListView::LatchRect(BRect itemRect, int32 level) const
{
	// In the 7 pixel margin left of the icon, one step in per level.
	float u = unit();
	float left = itemRect.left + roundf(1 * u) + level * roundf(14 * u);
	float top = itemRect.top + roundf((fLayout == B_SUMMARY_COMPACT ? 3 : 7)
		* u);
	return BRect(left, top, left + roundf(6 * u) - 1,
		top + roundf(16 * u) - 1);
}


BSummaryListItem*
BSummaryListView::_ItemAt(int32 index) const
{
	if (index < 0)
		return NULL;
	return dynamic_cast<BSummaryListItem*>(ItemAt(index));
}


BRect
BSummaryListView::_ActionFrame(BRect row, int32 action) const
{
	// 22 by 20 each, 1 apart, the last one at the right of the first line.
	float u = unit();
	float width = roundf(22 * u);
	float height = roundf(20 * u);
	int32 count = fActions.CountItems();
	float right = row.right - roundf((fLayout == B_SUMMARY_COMPACT ? 4 : 8)
		* u);
	float left = right - count * width - (count - 1) * roundf(1 * u) + 1;
	left += action * (width + roundf(1 * u));
	float lineTop = row.top + roundf((fLayout == B_SUMMARY_COMPACT ? 2 : 5)
		* u);
	float middle = lineTop + line_height(be_plain_font->Size()) / 2;
	float top = fLayout == B_SUMMARY_COMPACT ? row.top
		: roundf(middle - height / 2);
	return BRect(left, top, left + width - 1, top + height - 1);
}


int32
BSummaryListView::_ActionAt(BPoint where, int32* _row) const
{
	int32 row = IndexOf(where);
	if (_row != NULL)
		*_row = row;
	if (row < 0 || row != fHoverRow)
		return -1;
	// BListView::ItemFrame() is not const.
	BRect frame = const_cast<BSummaryListView*>(this)->ItemFrame(row);
	for (int32 index = 0; index < fActions.CountItems(); index++) {
		if (_ActionFrame(frame, index).Contains(where))
			return index;
	}
	return -1;
}


void
BSummaryListView::_SetHover(int32 row, int32 action)
{
	if (row == fHoverRow && action == fHoverAction)
		return;
	int32 oldRow = fHoverRow;
	fHoverRow = row;
	fHoverAction = action;
	if (oldRow >= 0 && oldRow != row)
		InvalidateItem(oldRow);
	if (row >= 0)
		InvalidateItem(row);

	const char* tip = NULL;
	Action* hovered = fActions.ItemAt(action);
	BSummaryListItem* item = _ItemAt(row);
	if (hovered != NULL) {
		tip = hovered->toolTip.String();
		if (item != NULL && item->IsEmphasized()
			&& hovered->alternateTip.Length() > 0)
			tip = hovered->alternateTip.String();
	}
	SetToolTip(tip);
}


void
BSummaryListView::_DrawActions(BSummaryListItem* item, BRect frame)
{
	float u = unit();
	float side = roundf(16 * u);
	for (int32 index = 0; index < fActions.CountItems(); index++) {
		Action* action = fActions.ItemAt(index);
		BRect button = _ActionFrame(frame, index);
		if (index == fHoverAction && action->enabled) {
			// The pressed look of the mockup's button under the mouse.
			rgb_color face = ui_color(B_CONTROL_BACKGROUND_COLOR);
			rgb_color edge = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
				B_DARKEN_2_TINT);
			float radius = theme_corner_radius(B_THEME_CORNER_CONTROL);
			SetHighColor(face);
			FillRoundRect(button, radius, radius);
			SetHighColor(edge);
			StrokeRoundRect(button, radius, radius);
		}
		const BBitmap* icon = action->icon;
		if (item->IsEmphasized() && action->alternateIcon != NULL)
			icon = action->alternateIcon;
		if (icon == NULL)
			continue;
		BPoint where(roundf((button.left + button.right + 1 - side) / 2),
			roundf((button.top + button.bottom + 1 - side) / 2));
		if (action->enabled)
			draw_icon(this, icon, where);
		else {
			BBitmap* faded = faded_copy(icon);
			draw_icon(this, faded, where);
			delete faded;
		}
	}
}


void BSummaryListView::_ReservedSummaryListView1() {}
void BSummaryListView::_ReservedSummaryListView2() {}
void BSummaryListView::_ReservedSummaryListView3() {}
void BSummaryListView::_ReservedSummaryListView4() {}


// #pragma mark - BSummaryTitleView


struct BSummaryTitleView::Title {
	BString	label;
	float	width;
};


BSummaryTitleView::BSummaryTitleView(const char* name, BMessage* sortMessage)
	:
	BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	BInvoker(sortMessage, NULL),
	fTitles(4),
	fLeftInset(0),
	fSortColumn(-1),
	fAscending(true)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


BSummaryTitleView::~BSummaryTitleView()
{
}


int32
BSummaryTitleView::AddTitle(const char* label, float width)
{
	Title* title = new(std::nothrow) Title;
	if (title == NULL)
		return -1;
	title->label = label;
	title->width = width;
	if (!fTitles.AddItem(title)) {
		delete title;
		return -1;
	}
	Invalidate();
	return fTitles.CountItems() - 1;
}


void
BSummaryTitleView::SetTitleWidth(int32 column, float width)
{
	Title* title = fTitles.ItemAt(column);
	if (title == NULL || title->width == width)
		return;
	title->width = width;
	Invalidate();
}


void
BSummaryTitleView::SetLeftInset(float inset)
{
	fLeftInset = inset;
	Invalidate();
}


void
BSummaryTitleView::SetSort(int32 column, bool ascending)
{
	fSortColumn = column;
	fAscending = ascending;
	Invalidate();
}


int32
BSummaryTitleView::SortColumn() const
{
	return fSortColumn;
}


bool
BSummaryTitleView::IsSortAscending() const
{
	return fAscending;
}


void
BSummaryTitleView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (Target() == NULL)
		SetTarget(Window());
}


BRect
BSummaryTitleView::_TitleFrame(int32 column) const
{
	BRect bounds = Bounds();
	float fixed = 0;
	for (int32 index = 0; index < fTitles.CountItems(); index++)
		fixed += fTitles.ItemAt(index)->width;
	float rest = std::max(0.0f, bounds.Width() + 1 - fixed);
	float left = bounds.left;
	for (int32 index = 0; index < fTitles.CountItems(); index++) {
		Title* title = fTitles.ItemAt(index);
		float width = title->width > 0 ? title->width : rest;
		if (index == column)
			return BRect(left, bounds.top, left + width - 1, bounds.bottom);
		left += width;
	}
	return BRect();
}


void
BSummaryTitleView::SetPlain(bool plain)
{
	if (IsPlain() == plain)
		return;
	_reserved[0] = plain ? 1 : 0;
	SetViewUIColor(plain ? B_DOCUMENT_BACKGROUND_COLOR : B_PANEL_BACKGROUND_COLOR);
	InvalidateLayout();
	Invalidate();
}


bool
BSummaryTitleView::IsPlain() const
{
	return _reserved[0] != 0;
}


void
BSummaryTitleView::Draw(BRect updateRect)
{
	(void)updateRect;
	float u = unit();
	BRect bounds = Bounds();
	if (IsPlain()) {
		// SetPlain(): the card's face, gray bold titles, a line under them
		rgb_color face = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color ink = ui_color(B_DOCUMENT_TEXT_COLOR);
		SetHighColor(face);
		FillRect(bounds);
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT));
		StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
		BFont font(be_bold_font);
		font.SetSize(be_plain_font->Size() * 11 / 12);
		SetFont(&font);
		SetLowColor(face);
		SetDrawingMode(B_OP_OVER);
		SetHighColor(mix_color(face, ink, 150));
		for (int32 index = 0; index < fTitles.CountItems(); index++) {
			BRect frame = _TitleFrame(index);
			BString label(fTitles.ItemAt(index)->label);
			float left = frame.left + roundf(8 * u) + (index == 0 ? fLeftInset : 0);
			font.TruncateString(&label, B_TRUNCATE_END,
				std::max(0.0f, frame.right - left));
			DrawString(label.String(), BPoint(left,
				baseline(font, frame.top, frame.bottom - 1)));
		}
		return;
	}
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color quiet = mix_color(panel, text, 150);
	SetHighColor(panel);
	FillRect(bounds);
	SetHighColor(tint_color(panel, B_DARKEN_2_TINT));
	StrokeLine(bounds.LeftBottom(), bounds.RightBottom());

	BFont font(be_plain_font);
	font.SetSize(be_plain_font->Size() * 11 / 12);
	SetFont(&font);
	SetLowColor(panel);
	SetDrawingMode(B_OP_OVER);
	for (int32 index = 0; index < fTitles.CountItems(); index++) {
		BRect frame = _TitleFrame(index);
		SetHighColor(mix_color(panel, text, 40));
		StrokeLine(BPoint(frame.right, frame.top),
			BPoint(frame.right, frame.bottom - 1));
		BString label(fTitles.ItemAt(index)->label);
		if (index == fSortColumn)
			label << (fAscending ? " \xE2\x96\xB4" : " \xE2\x96\xBE");
		float left = frame.left + roundf(6 * u) + (index == 0 ? fLeftInset : 0);
		font.TruncateString(&label, B_TRUNCATE_END,
			std::max(0.0f, frame.right - roundf(6 * u) - left));
		SetHighColor(index == fSortColumn ? text : quiet);
		DrawString(label.String(), BPoint(left,
			baseline(font, frame.top, frame.bottom - 1)));
	}
}


void
BSummaryTitleView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_FONTS_UPDATED:
		case B_COLORS_UPDATED:
			InvalidateLayout();
			Invalidate();
			break;
	}
	BView::MessageReceived(message);
}


void
BSummaryTitleView::MouseDown(BPoint where)
{
	if (IsPlain() && Message() == NULL)
		return;
	for (int32 index = 0; index < fTitles.CountItems(); index++) {
		if (!_TitleFrame(index).Contains(where))
			continue;
		if (index == fSortColumn)
			fAscending = !fAscending;
		else {
			fSortColumn = index;
			fAscending = true;
		}
		Invalidate();
		if (Message() != NULL) {
			BMessage copy(*Message());
			copy.AddInt32("column", fSortColumn);
			copy.AddBool("ascending", fAscending);
			Invoke(&copy);
		}
		return;
	}
}


BSize
BSummaryTitleView::MinSize()
{
	return BSize(roundf(40 * unit()), PreferredSize().height);
}


BSize
BSummaryTitleView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, PreferredSize().height);
}


BSize
BSummaryTitleView::PreferredSize()
{
	// The mockup's 18 at 12 points, with the line under it; the plain look
	// is the store's 30.
	if (IsPlain())
		return BSize(roundf(200 * unit()), roundf(30 * unit()));
	return BSize(roundf(200 * unit()), roundf(18 * unit()) - 1);
}


void BSummaryTitleView::_ReservedSummaryTitleView1() {}
void BSummaryTitleView::_ReservedSummaryTitleView2() {}


}	// namespace BAppearanceKit
