/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "AppListView.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <InterfaceDefs.h>
#include <List.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <PopUpMenu.h>
#include <R5UI.h>
#include <Window.h>

#include <algorithm>

#include "BitmapHolder.h"
#include "Model.h"
#include "PackageScreenshotInfo.h"
#include "SharedIcons.h"
#include "StoreCatalog.h"
#include "StoreMessages.h"
#include "StoreViews.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AppListView"


static const float kScreenshotActions = 90;
	// the least width of the button's part beside the screenshots (pixels
	// at 12 points)


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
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


//! The selected row: a tint of the accent, as the mockup's #e6f0ff.
static rgb_color
row_face(bool selected)
{
	rgb_color base = ui_color(B_LIST_BACKGROUND_COLOR);
	if (selected)
		base = mix_color(base, ui_color(B_STATUS_BAR_COLOR), 26);
	return base;
}


/*!	The heights of a table row's lines. A list that wraps its rows' line
	(the category page) takes the mockup's .crow, measured in it: the
	name 18 high, 2 under it, a line of the description 15.5 (11.5 at
	1.35), and the note under the buttons 17 after 3; with the 40 icon and
	10 above and under, a row of 61, or 68 with "Installed". The other
	tables take the fonts' own heights.
*/
struct RowLines {
	float	name;
	float	gap;
	float	line;
	float	note;
};


static RowLines
row_lines(const AppListView* list, const BFont& bold, const BFont& small)
{
	float u = unit();
	RowLines lines;
	lines.name = line_height(bold);
	lines.gap = 0;
	lines.line = line_height(small);
	lines.note = line_height(small);
	if (list != NULL && list->WrapsLines()) {
		lines.name = std::max(lines.name, roundf(18 * u));
		lines.gap = roundf(2 * u);
		lines.line = std::max(lines.line, roundf(15.5f * u));
		lines.note = std::max(lines.note, roundf(17 * u));
	}
	return lines;
}


// #pragma mark - AppRowItem


AppRowItem::AppRowItem(const char* packageName, const char* title, const char* line)
	:
	BListItem(),
	fPackageName(packageName),
	fTitle(title),
	fLine(line),
	fLineNoteAccent(false),
	fIcon(NULL),
	fIconTried(false),
	fMadeForR5(false),
	fOpen(false),
	fDimmed(false),
	fActionsEnabled(true),
	fMainHeight(0)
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
AppRowItem::SetLineNote(const char* note, bool accent)
{
	fLineNote = note;
	fLineNoteAccent = accent;
}


void
AppRowItem::AddColumn(const char* text, float width)
{
	AddColumn(text, width, NULL, COLUMN_PLAIN);
}


void
AppRowItem::AddColumn(const char* text, float width, const char* note,
	column_style style)
{
	Column column;
	column.text = text;
	column.width = width;
	column.note = note;
	column.style = style;
	fColumns.push_back(column);
}


void
AppRowItem::SetActionsEnabled(bool enabled)
{
	fActionsEnabled = enabled;
}


void
AppRowItem::SetActionNote(const char* note)
{
	fActionNote = note;
}


void
AppRowItem::AddAction(const char* label, uint32 what, bool accent)
{
	AddAction(label, what, accent ? ACTION_ACCENT : ACTION_PLAIN);
}


void
AppRowItem::AddAction(const char* label, uint32 what, action_style style)
{
	Action action;
	action.label = label;
	action.what = what;
	action.style = style;
	fActions.push_back(action);
}


void
AppRowItem::SetDetail(const char* detail, const char* title)
{
	fDetail = detail;
	fDetail.Trim();
	fDetailTitle = title;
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
AppRowItem::SetMatch(const char* query)
{
	fMatch = query;
}


void
AppRowItem::SetDimmed(bool dimmed)
{
	fDimmed = dimmed;
}


/*static*/ float
AppRowItem::_LabelWidth(const char* label, action_style style)
{
	// .btn.sm: 14 at each side, 12 high text; .acc: 22; a link: its text
	BFont font(be_plain_font);
	if (style == ACTION_LINK) {
		font.SetFace(B_BOLD_FACE);
		return ceilf(font.StringWidth(label));
	}
	if (style == ACTION_ACCENT)
		font.SetFace(B_BOLD_FACE);
	float padding = style == ACTION_ACCENT ? 22 : 14;
	return ceilf(font.StringWidth(label) + 2 * padding * unit());
}


float
AppRowItem::_ActionWidth(BView* owner, int32 index) const
{
	return _LabelWidth(_ActionLabel(owner, index).String(), fActions[index].style);
}


/*!	The buttons as _ActionFrame() places them, 12 from the right end, and 8
	before the first.
*/
float
AppRowItem::ActionsWidth(bool busy) const
{
	if (fActions.empty())
		return 0;

	float u = unit();
	float width = roundf(12 * u) + roundf(8 * u);
	for (size_t i = 0; i + 1 < fActions.size(); i++) {
		width += _LabelWidth(fActions[i].label.String(), fActions[i].style)
			+ roundf((fActions[i].style == ACTION_LINK ? 12 : 6) * u);
	}

	const Action& last = fActions.back();
	float widest = _LabelWidth(last.label.String(), last.style);
	for (int32 i = 0; busy && i < StoreCatalog::BUSY_STATE_COUNT; i++) {
		const char* label
			= StoreCatalog::BusyText(static_cast<StoreCatalog::busy_state>(i));
		widest = std::max(widest, _LabelWidth(label, last.style));
	}
	return width + widest;
}


/*!	What the app's install, update or removal says while it waits or runs
	(StoreCatalog::SetBusy()); empty when none does.
*/
BString
AppRowItem::_BusyLabel(BView* owner) const
{
	AppListView* list = dynamic_cast<AppListView*>(owner);
	if (list == NULL || list->BusySource() == NULL)
		return BString();
	return list->BusySource()->BusyLabel(fPackageName);
}


/*!	The label of action \a index: the last, rightmost button says what runs
	while the app is busy.
*/
BString
AppRowItem::_ActionLabel(BView* owner, int32 index) const
{
	if (index == static_cast<int32>(fActions.size()) - 1) {
		BString busy = _BusyLabel(owner);
		if (!busy.IsEmpty())
			return busy;
	}
	return fActions[index].label;
}


/*!	The frame of action \a index; the actions sit at the right end of the
	row, in the middle of its first part, the last one rightmost; 6 apart,
	a link 12 before the next.
*/
BRect
AppRowItem::_ActionFrame(BView* owner, BRect frame, int32 index) const
{
	float u = unit();
	float height = roundf(28 * u);
	float mainHeight = fMainHeight > 0 ? fMainHeight : frame.Height() + 1;
	float block = height;
	if (!fActionNote.IsEmpty()) {
		block += roundf(3 * u) + row_lines(dynamic_cast<AppListView*>(owner),
			BFont(be_bold_font), store_font(11.5f, false)).note;
	}
	float top = roundf(frame.top + (mainHeight - block) / 2);
	float right = frame.right - roundf(12 * u);
	for (int32 i = static_cast<int32>(fActions.size()) - 1; i > index; i--) {
		right -= _ActionWidth(owner, i)
			+ roundf((fActions[i - 1].style == ACTION_LINK ? 12 : 6) * u);
	}
	float width = _ActionWidth(owner, index);
	return BRect(right - width, top, right, top + height - 1);
}


int32
AppRowItem::ActionAt(BView* owner, BPoint where, BRect frame) const
{
	if (!fActionsEnabled || !_BusyLabel(owner).IsEmpty())
		return -1;
	for (size_t i = 0; i < fActions.size(); i++) {
		if (_ActionFrame(owner, frame, i).Contains(where))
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
	if (list == NULL || list->StoreModel() == NULL || !list->IconsShown())
		return;
	fIcon = StoreCatalog::Icon(*list->StoreModel(), fPackageName,
		roundf(list->IconSide() * unit()));
}


/*!	The room for the name and its line in a table: what DrawItem() leaves
	between the icon and the columns.
*/
float
AppRowItem::_TextWidth(BView* owner) const
{
	float u = unit();
	AppListView* list = dynamic_cast<AppListView*>(owner);
	if (list == NULL)
		return 0;
	BRect bounds = owner->Bounds();
	float right = bounds.right - list->ActionsWidth();
	for (size_t i = 0; i < fColumns.size(); i++)
		right -= roundf(fColumns[i].width * u);
	float left = bounds.left + roundf(8 * u);
	if (HasDetail() || !list->IconsShown())
		left += roundf(15 * u);
	if (list->IconsShown())
		left += roundf(list->IconSide() * u) + roundf(10 * u);
	return std::max(0.0f, right - left - roundf(8 * u));
}


void
AppRowItem::Update(BView* owner, const BFont* font)
{
	float u = unit();
	AppListView* list = dynamic_cast<AppListView*>(owner);
	bool table = list != NULL && list->IsTable();
	bool shots = list != NULL && list->Catalog() != NULL;
	bool icons = list == NULL || list->IconsShown();
	BFont bold(be_bold_font);
	BFont plain(be_plain_font);
	BFont small = store_font(11.5f, false);

	float height;
	if (shots) {
		// .res: 8 above and under the 70 high screenshots
		float text = line_height(bold) + line_height(small);
		if (fMadeForR5)
			text += line_height(small);
		height = std::max(std::max(roundf(70 * u), roundf(40 * u)), text) + roundf(16 * u);
	} else if (table) {
		// td: 7 above and under (RowInset()); the 28 high buttons
		fLineLines.clear();
		if (list->WrapsLines() && !fLine.IsEmpty()) {
			// at the room the name column really has, at most two lines;
			// the rest ends the second in "…"
			float room = _TextWidth(owner);
			if (room > 0) {
				wrap_text(fLine, small, room, fLineLines);
				if (fLineLines.size() > 2) {
					BString rest(fLineLines[1]);
					for (size_t i = 2; i < fLineLines.size(); i++)
						rest << ' ' << fLineLines[i];
					small.TruncateString(&rest, B_TRUNCATE_END, room);
					fLineLines.resize(2);
					fLineLines[1] = rest;
				}
			}
		}
		RowLines lines = row_lines(list, bold, small);
		float text = lines.name;
		if (!fLineLines.empty())
			text += lines.gap + fLineLines.size() * lines.line;
		else if (!fLine.IsEmpty())
			text += lines.gap + lines.line;
		if (!fLineNote.IsEmpty())
			text += lines.line;
		for (size_t i = 0; i < fColumns.size(); i++) {
			if (!fColumns[i].note.IsEmpty())
				text = std::max(text, line_height(bold) + line_height(small));
		}
		float least = std::max(roundf(28 * u),
			icons ? roundf(list->IconSide() * u) : 0);
		if (!fActionNote.IsEmpty())
			least = std::max(least, roundf(31 * u) + lines.note);
		height = std::max(least, text) + 2 * roundf(list->RowInset() * u);
		// .crow's line under the row is a pixel of its own
		if (list->WrapsLines())
			height += 1;
	} else {
		float textHeight = line_height(bold) + line_height(*font);
		if (!fLineNote.IsEmpty())
			textHeight += line_height(small);
		height = std::max(roundf(32 * u), textHeight) + roundf(20 * u);
	}
	fMainHeight = height;

	fDetailLines.clear();
	if (fOpen) {
		float width = owner->Bounds().Width() - roundf((table ? 120 : 60) * u);
		wrap_text(fDetail, *font, std::max(width, 100.0f), fDetailLines);
		height += fDetailLines.size() * line_height(*font) + roundf(12 * u);
		if (!fDetailTitle.IsEmpty())
			height += line_height(bold);
	}

	SetHeight(height);
	SetWidth(owner->Bounds().Width());
}


void
AppRowItem::_DrawActions(BView* owner, BRect frame, rgb_color base)
{
	float u = unit();
	BFont plain(be_plain_font);
	BFont bold(be_bold_font);
	// gray while the app's job waits or runs, the last button saying so
	bool enabled = fActionsEnabled && _BusyLabel(owner).IsEmpty();
	for (size_t i = 0; i < fActions.size(); i++) {
		BRect button = _ActionFrame(owner, frame, i);
		const Action& action = fActions[i];
		const BFont& font = action.style == ACTION_PLAIN ? plain : bold;
		rgb_color ink = ui_color(B_CONTROL_TEXT_COLOR);
		if (action.style == ACTION_ACCENT) {
			// .acc: the accent, round only under R5 Modern; gray as a
			// disabled BAccentButton (its colours)
			float radius = BAppearanceKit::theme_corner_radius(
				BAppearanceKit::B_THEME_CORNER_CONTROL);
			rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
			rgb_color fill = enabled ? accent : mix_color(accent, base, 110);
			owner->SetHighColor(fill);
			owner->FillRoundRect(button, radius, radius);
			ink = r5_label_color_on(accent);
			if (!enabled)
				ink = mix_color(ink, fill, 140);
		} else if (action.style == ACTION_LINK) {
			// .iupd: accent text, no frame
			ink = ui_color(B_STATUS_BAR_COLOR);
		} else {
			// .btn: the control look's own button, square or round as the
			// look draws it
			rgb_color buttonBase = ui_color(B_CONTROL_BACKGROUND_COLOR);
			BRect rect(button);
			uint32 flags = enabled ? 0 : BControlLook::B_DISABLED;
			be_control_look->DrawButtonFrame(owner, rect, frame, buttonBase, base, flags);
			be_control_look->DrawButtonBackground(owner, rect, frame, buttonBase, flags);
			if (!enabled)
				ink = mix_color(buttonBase, ink, 120);
		}
		owner->SetFont(&font);
		owner->SetHighColor(ink);
		owner->SetDrawingMode(B_OP_OVER);
		BString label = _ActionLabel(owner, i);
		float labelWidth = font.StringWidth(label.String());
		font_height height;
		font.GetHeight(&height);
		owner->DrawString(label.String(),
			BPoint(roundf(button.left + (button.Width() + 1 - labelWidth) / 2),
				roundf((button.top + button.bottom + height.ascent - height.descent) / 2)));
	}

	// .act .inst: small and gray, 3 under the buttons, at their right
	if (!fActionNote.IsEmpty() && !fActions.empty()) {
		BRect last = _ActionFrame(owner, frame, fActions.size() - 1);
		BFont small = store_font(11.5f, false);
		float note = row_lines(dynamic_cast<AppListView*>(owner), bold, small).note;
		owner->SetFont(&small);
		owner->SetHighColor(mix_color(base, ui_color(B_LIST_ITEM_TEXT_COLOR), 150));
		owner->DrawString(fActionNote.String(),
			BPoint(last.right - small.StringWidth(fActionNote.String()) + 1,
				last.bottom + 1 + roundf(3 * u) + roundf((note - line_height(small)) / 2)
					+ ascent_of(small)));
	}
}


/*!	One column of a table at \a left: its text, and its note under it in
	small gray (the mockup's .crate em); a rating with the blue star before
	it, in bold (.crate .st, .crate b).
*/
void
AppRowItem::_DrawColumn(BView* owner, const Column& column, float left, BRect head,
	rgb_color text, rgb_color sub)
{
	float u = unit();
	AppListView* list = dynamic_cast<AppListView*>(owner);
	bool quiet = (list != NULL && list->QuietColumns()) || fDimmed;
	BFont plain(be_plain_font);
	BFont bold(be_bold_font);
	BFont small = store_font(11.5f, false);
	const BFont& font = column.style == COLUMN_RATING ? bold : plain;
	float width = roundf(column.width * u);
	float x = left + roundf(8 * u);
	float room = std::max(0.0f, width - roundf(16 * u));

	BString note(column.note);
	if (column.style == COLUMN_DOWNLOAD && list != NULL && list->BusySource() != NULL)
		note = list->BusySource()->RequiresNote(fPackageName);

	float baseline;
	if (note.IsEmpty()) {
		font_height height;
		font.GetHeight(&height);
		baseline = roundf((head.top + head.bottom + height.ascent - height.descent) / 2);
	} else {
		float block = line_height(font) + line_height(small);
		baseline = roundf((head.top + head.bottom + 1 - block) / 2) + ascent_of(font);
	}

	if (column.style == COLUMN_RATING) {
		BitmapHolderRef star = SharedIcons::IconStarBlue12Scaled();
		if (star.IsSet() && star->Bitmap() != NULL) {
			const BBitmap* bitmap = star->Bitmap();
			BRect bounds = bitmap->Bounds();
			float top = roundf(baseline - ascent_of(font) / 2 - (bounds.Height() + 1) / 2);
			owner->SetDrawingMode(B_OP_ALPHA);
			owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			owner->DrawBitmap(bitmap, BPoint(x, top));
			owner->SetDrawingMode(B_OP_OVER);
			x += bounds.Width() + 1 + roundf(3 * u);
			room = std::max(0.0f, room - bounds.Width() - 1 - roundf(3 * u));
		}
	}

	BString columnText(column.text);
	owner->SetFont(&font);
	owner->TruncateString(&columnText, B_TRUNCATE_END, room);
	owner->SetHighColor(quiet ? sub : text);
	owner->DrawString(columnText.String(), BPoint(x, baseline));

	if (!note.IsEmpty()) {
		owner->SetFont(&small);
		owner->TruncateString(&note, B_TRUNCATE_END, std::max(0.0f, width - roundf(16 * u)));
		owner->SetHighColor(sub);
		owner->DrawString(note.String(), BPoint(left + roundf(8 * u),
			baseline - ascent_of(font) + line_height(font) + ascent_of(small)));
	}
}


/*!	The first two screenshots, 118 by 70, 6 apart (the mockup's .res .shots):
	the piece that the app's card shows, or cut to fit from the top. One that
	is not here yet is asked for.
*/
void
AppRowItem::_DrawShots(BView* owner, BRect area, rgb_color base)
{
	AppListView* list = dynamic_cast<AppListView*>(owner);
	if (list == NULL || list->Catalog() == NULL)
		return;
	const StoreApp* app = list->Catalog()->Find(fPackageName);
	if (app == NULL)
		return;
	float u = unit();
	float width = roundf(118 * u);
	float height = roundf(70 * u);
	float top = roundf(area.top + (area.Height() + 1 - height) / 2);
	float left = area.left;
	float radius = BAppearanceKit::theme_corner_radius(
			BAppearanceKit::B_THEME_CORNER_CONTROL) > 0
		? roundf(5 * u) : 0;
	rgb_color line = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT);
	int32 count = 0;
	if (app->package->ScreenshotInfo().IsSet())
		count = app->package->ScreenshotInfo()->Count();
	// an app without screenshots shows no empty boxes; the gray box is
	// only the place of a screenshot that is still on its way
	if (count == 0)
		return;
	// one the server did not give counts as not there (StoreWindow)
	if (list->Catalog()->PictureMissing(StoreCatalog::Thumbnail(app->package, 0)))
		return;
	if (count > 1
		&& list->Catalog()->PictureMissing(StoreCatalog::Thumbnail(app->package, 1))) {
		count = 1;
	}
	for (int32 i = 0; i < 2; i++) {
		BRect frame(left, top, left + width - 1, top + height - 1);
		left += width + roundf(6 * u);
		if (frame.right > area.right)
			break;
		// a lone screenshot shows twice, as in the mockup's rows
		int32 index = count > 1 ? i : 0;
		const BBitmap* picture = NULL;
		if (count > 0) {
			ScreenshotCoordinate coordinate = StoreCatalog::Thumbnail(app->package, index);
			picture = list->Catalog()->Picture(coordinate);
			if (picture == NULL && coordinate.IsValid())
				list->WantScreenshot(coordinate);
		}
		owner->SetHighColor(line);
		owner->FillRoundRect(frame, radius, radius);
		BRect inner = frame.InsetByCopy(1, 1);
		owner->SetHighColor(mix_color(base, ui_color(B_STATUS_BAR_COLOR), 45));
		owner->FillRoundRect(inner, std::max(0.0f, radius - 1), std::max(0.0f, radius - 1));
		bool whole = false;
		BRect part = StoreCatalog::PicturePart(app->package, index, picture,
			kPicturePartMargin, &whole);
		if (whole)
			r5_draw_picture_whole(owner, picture, part, inner);
		else if (picture != NULL)
			store_draw_cover(owner, picture, part, inner);
	}
}


void
AppRowItem::_DrawDetail(BView* owner, float left, float top, rgb_color text,
	rgb_color sub)
{
	BFont plain(be_plain_font);
	BFont bold(be_bold_font);
	if (!fDetailTitle.IsEmpty()) {
		owner->SetFont(&bold);
		owner->SetHighColor(text);
		owner->DrawString(fDetailTitle.String(), BPoint(left, top + ascent_of(bold)));
		top += line_height(bold);
	}
	owner->SetFont(&plain);
	owner->SetHighColor(fDetailTitle.IsEmpty() ? text : sub);
	for (size_t i = 0; i < fDetailLines.size(); i++) {
		owner->DrawString(fDetailLines[i].String(), BPoint(left, top + ascent_of(plain)));
		top += line_height(plain);
	}
}


void
AppRowItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	_LoadIcon(owner);

	float u = unit();
	AppListView* list = dynamic_cast<AppListView*>(owner);
	bool table = list != NULL && list->IsTable();
	bool shots = list != NULL && list->Catalog() != NULL;
	rgb_color base = row_face(IsSelected());
	rgb_color text = ui_color(B_LIST_ITEM_TEXT_COLOR);
	rgb_color sub = mix_color(base, text, 150);
	if (fDimmed)
		text = sub;

	owner->PushState();
	owner->SetLowColor(base);
	owner->FillRect(frame, B_SOLID_LOW);

	// a quiet line between rows
	owner->SetHighColor(mix_color(base, text, 30));
	owner->StrokeLine(frame.LeftBottom(), frame.RightBottom());

	BFont plain(be_plain_font);
	BFont bold(be_bold_font);
	BFont small = store_font(11.5f, false);
	BRect head(frame);
	head.bottom = frame.top + (fMainHeight > 0 ? fMainHeight : frame.Height() + 1) - 1;

	// the buttons at the right
	float right = frame.right - roundf(10 * u);
	if (table || shots)
		right = frame.right - list->ActionsWidth();
	else if (!fActions.empty())
		right = _ActionFrame(owner, frame, 0).left - roundf(12 * u);
	_DrawActions(owner, frame, base);

	float left = frame.left + roundf((table || shots ? 8 : 10) * u);
	float iconSide = roundf((list != NULL ? list->IconSide() : 32) * u);

	// the columns: in a table left-aligned at their widths, otherwise
	// right-aligned before the buttons
	owner->SetFont(&plain);
	if (table) {
		float columnLeft = right;
		for (size_t i = 0; i < fColumns.size(); i++)
			columnLeft -= roundf(fColumns[i].width * u);
		float x = columnLeft;
		for (size_t i = 0; i < fColumns.size(); i++) {
			_DrawColumn(owner, fColumns[i], x, head, text, sub);
			x += roundf(fColumns[i].width * u);
		}
		owner->SetFont(&plain);
		right = columnLeft;
	} else if (shots) {
		// the screenshots' column, 250 wide, before the button's
		BRect area(right - roundf(250 * u) + roundf(8 * u), head.top, right, head.bottom);
		_DrawShots(owner, area, base);
		right -= roundf(250 * u);
	} else {
		float columnBaseline = head.top + roundf(10 * u) + ascent_of(bold);
		for (int32 i = static_cast<int32>(fColumns.size()) - 1; i >= 0; i--) {
			float width = roundf(fColumns[i].width * u);
			BString columnText(fColumns[i].text);
			owner->TruncateString(&columnText, B_TRUNCATE_END, width);
			owner->SetHighColor(sub);
			owner->DrawString(columnText.String(),
				BPoint(right - plain.StringWidth(columnText.String()), columnBaseline));
			right -= width + roundf(12 * u);
		}
	}

	// a row that opens: the chevron first (the mockup's .chev)
	if (table && HasDetail()) {
		float side = roundf(5 * u);
		float middle = roundf((head.top + head.bottom) / 2);
		owner->SetHighColor(sub);
		if (fOpen) {
			owner->FillTriangle(BPoint(left, middle - roundf(2 * u)),
				BPoint(left + 2 * side - 2, middle - roundf(2 * u)),
				BPoint(left + side - 1, middle + side - roundf(2 * u)));
		} else {
			owner->FillTriangle(BPoint(left + 1, middle - side + 1),
				BPoint(left + 1, middle + side - 1), BPoint(left + side, middle));
		}
		left += roundf(15 * u);
	} else if (table && list != NULL && !list->IconsShown())
		left += roundf(15 * u);

	// the icon
	if (fIcon != NULL) {
		float top = roundf((head.top + head.bottom + 1 - iconSide) / 2);
		if (!table && !shots)
			top = head.top + roundf(10 * u);
		owner->SetDrawingMode(B_OP_ALPHA);
		owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		owner->DrawBitmap(fIcon, BRect(left, top, left + iconSide - 1, top + iconSide - 1));
		owner->SetDrawingMode(B_OP_OVER);
		left += iconSide + roundf(10 * u);
	} else if (list == NULL || list->IconsShown())
		left += iconSide + roundf(10 * u);
	owner->SetDrawingMode(B_OP_OVER);

	float textLeft = left;
	float textWidth = std::max(0.0f, right - textLeft - roundf(8 * u));

	// the lines of the name part, centred in a table or with screenshots
	RowLines lines = row_lines(list, bold, small);
	if (!table) {
		lines.name = line_height(bold);
		lines.gap = 0;
	}
	float textHeight = line_height(bold);
	if (shots) {
		textHeight += line_height(small);
		if (fMadeForR5)
			textHeight += line_height(small);
	} else if (table) {
		textHeight = lines.name;
		if (!fLineLines.empty())
			textHeight += lines.gap + fLineLines.size() * lines.line;
		else if (!fLine.IsEmpty())
			textHeight += lines.gap + lines.line;
		if (!fLineNote.IsEmpty())
			textHeight += lines.line;
	}
	float top = head.top + roundf(10 * u);
	if (table || shots)
		top = roundf((head.top + head.bottom + 1 - textHeight) / 2);

	// the name; outside the screenshot rows the faint "Made for R5"
	// follows it (L23)
	BString title(fTitle);
	BString label(B_TRANSLATE("Made for R5"));
	float labelWidth = fMadeForR5 && !shots
		? store_faint_label_width(label.String()) + roundf(8 * u) : 0;
	owner->SetFont(&bold);
	owner->TruncateString(&title, B_TRUNCATE_END, std::max(0.0f, textWidth - labelWidth));
	float baseline = top + roundf((lines.name - line_height(bold)) / 2) + ascent_of(bold);
	r5_draw_text_matches(owner, bold, title.String(), BPoint(textLeft, baseline),
		fMatch.String(), base, IsSelected());
	owner->SetHighColor(text);
	owner->DrawString(title.String(), BPoint(textLeft, baseline));
	if (fMadeForR5 && !shots) {
		store_draw_faint_label(owner, label.String(),
			BPoint(textLeft + bold.StringWidth(title.String()) + roundf(8 * u), baseline),
			base);
	}
	float y = top + lines.name + lines.gap;

	// the line and its note
	const BFont& lineFont = table || shots ? small : plain;
	if (table && !fLineLines.empty()) {
		// the whole line, over the lines it needs (SetWrapsLines())
		owner->SetFont(&lineFont);
		float lift = roundf((lines.line - line_height(lineFont)) / 2);
		for (size_t i = 0; i < fLineLines.size(); i++) {
			BPoint where(textLeft, y + lift + ascent_of(lineFont));
			r5_draw_text_matches(owner, lineFont, fLineLines[i].String(), where,
				fMatch.String(), base, IsSelected());
			owner->SetHighColor(sub);
			owner->DrawString(fLineLines[i].String(), where);
			y += lines.line;
		}
	} else if (!fLine.IsEmpty()) {
		owner->SetFont(&lineFont);
		BString line(fLine);
		owner->TruncateString(&line, B_TRUNCATE_END, textWidth);
		r5_draw_text_matches(owner, lineFont, line.String(),
			BPoint(textLeft, y + ascent_of(lineFont)), fMatch.String(), base, IsSelected());
		owner->SetHighColor(fDimmed || table || shots ? sub : mix_color(base, text, 200));
		owner->DrawString(line.String(), BPoint(textLeft, y + ascent_of(lineFont)));
		y += line_height(lineFont);
	}
	if (shots && fMadeForR5) {
		store_draw_faint_label(owner, label.String(),
			BPoint(textLeft, y + ascent_of(small)), base);
		y += line_height(small);
	}
	if (!fLineNote.IsEmpty()) {
		BFont note(small);
		if (fLineNoteAccent)
			note.SetFace(B_BOLD_FACE);
		owner->SetFont(&note);
		owner->SetHighColor(fLineNoteAccent ? ui_color(B_STATUS_BAR_COLOR) : sub);
		BString noteText(fLineNote);
		owner->TruncateString(&noteText, B_TRUNCATE_END, textWidth);
		owner->DrawString(noteText.String(), BPoint(textLeft, y + ascent_of(note)));
		y += line_height(note);
	}

	// an open row: what is new in that version
	if (fOpen && !fDetailLines.empty())
		_DrawDetail(owner, textLeft, head.bottom + 1, text, sub);

	owner->PopState();
}


// #pragma mark - AppListView


AppListView::AppListView(const char* name, Model* model)
	:
	BListView(name, B_SINGLE_SELECTION_LIST,
		B_WILL_DRAW | B_NAVIGABLE | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fModel(model),
	fCatalog(NULL),
	fBusySource(NULL),
	fContextMenu(false),
	fOpensApp(true),
	fActionsWidth(0),
	fReservedActions(0),
	fIconsShown(true),
	fQuietColumns(false),
	fIconSide(0),
	fWrapsLines(false),
	fRowInset(7),
	fMeasuredWidth(-1),
	fWantPosted(false),
	fOpenIndex(-1)
{
}


void
AppListView::SetTable(float actionsWidth)
{
	fActionsWidth = std::max(0.0f, actionsWidth);
}


void
AppListView::ReserveActions(const AppRowItem& row, float extra)
{
	fReservedActions = std::max(fReservedActions,
		row.ActionsWidth(fBusySource != NULL) + extra);
}


float
AppListView::ActionsWidth() const
{
	float least = IsTable() ? fActionsWidth : (fCatalog != NULL ? kScreenshotActions : 0);
	return std::max(roundf(least * unit()), fReservedActions);
}


bool
AppListView::IsTable() const
{
	return fActionsWidth > 0;
}


void
AppListView::SetIconsShown(bool shown)
{
	fIconsShown = shown;
}


bool
AppListView::IconsShown() const
{
	return fIconsShown;
}


void
AppListView::SetQuietColumns(bool quiet)
{
	fQuietColumns = quiet;
}


bool
AppListView::QuietColumns() const
{
	return fQuietColumns;
}


void
AppListView::SetIconSide(float side)
{
	fIconSide = std::max(0.0f, side);
}


float
AppListView::IconSide() const
{
	if (fIconSide > 0)
		return fIconSide;
	return fCatalog != NULL ? 40 : 32;
}


void
AppListView::SetWrapsLines(bool wraps)
{
	fWrapsLines = wraps;
}


bool
AppListView::WrapsLines() const
{
	return fWrapsLines;
}


void
AppListView::SetRowInset(float inset)
{
	fRowInset = std::max(0.0f, inset);
}


float
AppListView::RowInset() const
{
	return fRowInset;
}


void
AppListView::SetShowsScreenshots(StoreCatalog* catalog)
{
	fCatalog = catalog;
}


StoreCatalog*
AppListView::Catalog() const
{
	return fCatalog;
}


void
AppListView::SetBusySource(StoreCatalog* catalog)
{
	fBusySource = catalog;
}


StoreCatalog*
AppListView::BusySource() const
{
	return fBusySource;
}


/*!	Called by a row that is drawn without its screenshot: asked for once,
	then the window is told (without waiting on its port).
*/
void
AppListView::WantScreenshot(const ScreenshotCoordinate& coordinate)
{
	BString key = coordinate.Key();
	if (fAsked.find(key) != fAsked.end())
		return;
	fAsked.insert(key);
	fWanted.push_back(coordinate);
	if (fWantPosted || Window() == NULL)
		return;
	fWantPosted = true;
	BMessage message(MSG_STORE_WANT_SCREENSHOTS);
	Window()->PostMessage(&message);
}


std::vector<ScreenshotCoordinate>
AppListView::WantedScreenshots()
{
	std::vector<ScreenshotCoordinate> wanted;
	wanted.swap(fWanted);
	fWantPosted = false;
	return wanted;
}


void
AppListView::ScreenshotCached(const ScreenshotCoordinate& coordinate)
{
	// here now: a row may ask for it again once the catalog has dropped it
	fAsked.erase(coordinate.Key());
	if (fCatalog != NULL)
		Invalidate();
}


void
AppListView::SetOpensApp(bool opens)
{
	fOpensApp = opens;
}


/*!	A double click or Enter (BListView) opens the chosen row's app page.
	BListView calls this for a new selection too, as a notification: that
	opens nothing (the arrow keys, a list that is filled again).
*/
status_t
AppListView::Invoke(BMessage* message)
{
	bool notify = false;
	InvokeKind(&notify);
	AppRowItem* item = dynamic_cast<AppRowItem*>(ItemAt(CurrentSelection()));
	if (notify || !fOpensApp || item == NULL)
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
	// Rows that wrap their line, or an open row's detail, are measured at
	// the width they are drawn at: rows added while the page was hidden
	// were measured at the width the list had then (lead, 21 Dec 2026: a
	// word per line).
	bool wraps = fWrapsLines || fOpenIndex >= 0;
	if (wraps && CountItems() > 0 && Bounds().Width() != fMeasuredWidth) {
		FrameResized(Bounds().Width(), Bounds().Height());
		Invalidate();
		return;
	}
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


/*!	BListView measures every row again (_UpdateItems()); the width is
	kept for Draw().
*/
void
AppListView::FrameResized(float newWidth, float newHeight)
{
	BListView::FrameResized(newWidth, newHeight);
	fMeasuredWidth = Bounds().Width();
}


void
AppListView::MouseDown(BPoint where)
{
	int32 index = IndexOf(where);
	AppRowItem* item = dynamic_cast<AppRowItem*>(ItemAt(index));
	if (item != NULL) {
		int32 buttons = B_PRIMARY_MOUSE_BUTTON;
		if (Window()->CurrentMessage() != NULL)
			Window()->CurrentMessage()->FindInt32("buttons", &buttons);
		// only the primary button presses: a right click on Uninstall asks
		// for the menu, it does not uninstall
		int32 action = item->ActionAt(this, where, ItemFrame(index));
		if (action >= 0 && (buttons & B_PRIMARY_MOUSE_BUTTON) != 0) {
			_SendAction(item, item->ActionWhat(action));
			return;
		}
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
	// MakeEmpty() deselects the rows first, so they are deleted after it
	BList items(CountItems());
	for (int32 i = 0; i < CountItems(); i++)
		items.AddItem(ItemAt(i));
	MakeEmpty();
	for (int32 i = items.CountItems() - 1; i >= 0; i--)
		delete static_cast<BListItem*>(items.ItemAtFast(i));
	fOpenIndex = -1;
	// a screenshot asked for and not come is asked for again by its row
	fAsked.clear();
	fWanted.clear();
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


// #pragma mark - AppListPlace


AppListPlace::AppListPlace(AppListView* list)
	:
	fList(list),
	fTop(list->Bounds().LeftTop())
{
	AppRowItem* item = dynamic_cast<AppRowItem*>(list->ItemAt(list->CurrentSelection()));
	if (item != NULL) {
		fPackageName = item->PackageName();
		fDepot = item->Depot();
	}
}


AppListPlace::~AppListPlace()
{
	for (int32 i = 0; !fPackageName.IsEmpty() && i < fList->CountItems(); i++) {
		AppRowItem* item = dynamic_cast<AppRowItem*>(fList->ItemAt(i));
		if (item != NULL && fPackageName == item->PackageName() && fDepot == item->Depot()) {
			fList->Select(i);
			break;
		}
	}
	// after Select(), which makes a row with a detail higher; a list that
	// became shorter stops at its end
	fList->ScrollTo(fTop);
}
