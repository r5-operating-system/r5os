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
#include "PackageScreenshotInfo.h"
#include "StoreCatalog.h"
#include "StoreMessages.h"
#include "StoreViews.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AppListView"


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
/*!	Marks every word of \a query that occurs in \a drawn, a text drawn
	with \a font from \a start: a yellow plate on an ordinary row, a light
	one on the chosen row, mixed into the row's colour as
	BSummaryListItem::SetMatch() does, so it follows dark mode. Its
	corners follow the theme. The text is drawn over it afterwards.
*/
static void
draw_matches(BView* owner, const BFont& font, const BString& drawn, BPoint start,
	const BString& query, rgb_color row, bool selected)
{
	if (query.IsEmpty() || drawn.IsEmpty())
		return;
	rgb_color plate = selected ? mix_color(row, make_color(255, 255, 255), 90)
		: mix_color(row, make_color(255, 203, 0), 140);
	float radius = store_corner(BAppearanceKit::B_THEME_CORNER_CONTROL) > 0 ? 2 : 0;
	font_height height;
	font.GetHeight(&height);
	owner->SetHighColor(plate);
	BString words(query);
	int32 begin = 0;
	while (begin < words.Length()) {
		int32 end = words.FindFirst(' ', begin);
		if (end < 0)
			end = words.Length();
		BString word;
		words.CopyInto(word, begin, end - begin);
		begin = end + 1;
		if (word.Length() < 2)
			continue;
		int32 from = 0;
		int32 found;
		while ((found = drawn.IFindFirst(word, from)) >= 0) {
			BString before;
			drawn.CopyInto(before, 0, found);
			BString part;
			drawn.CopyInto(part, found, word.Length());
			float left = start.x + font.StringWidth(before.String());
			float right = left + font.StringWidth(part.String());
			owner->FillRoundRect(BRect(left - 1, start.y - ceilf(height.ascent) - 1, right,
				start.y + ceilf(height.descent)), radius, radius);
			from = found + word.Length();
		}
	}
	// the text goes over the plates
	owner->SetDrawingMode(B_OP_OVER);
}


static rgb_color
row_face(bool selected)
{
	rgb_color base = ui_color(B_LIST_BACKGROUND_COLOR);
	if (selected)
		base = mix_color(base, ui_color(B_STATUS_BAR_COLOR), 26);
	return base;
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
	Column column;
	column.text = text;
	column.width = width;
	fColumns.push_back(column);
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


float
AppRowItem::_ActionWidth(const Action& action) const
{
	// .btn.sm: 14 at each side, 12 high text; .acc: 22; a link: its text
	float u = unit();
	BFont font(be_plain_font);
	if (action.style == ACTION_LINK) {
		font.SetFace(B_BOLD_FACE);
		return ceilf(font.StringWidth(action.label.String()));
	}
	if (action.style == ACTION_ACCENT)
		font.SetFace(B_BOLD_FACE);
	float padding = action.style == ACTION_ACCENT ? 22 : 14;
	return ceilf(font.StringWidth(action.label.String()) + 2 * padding * u);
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
	float top = roundf(frame.top + (mainHeight - height) / 2);
	float right = frame.right - roundf(12 * u);
	for (int32 i = static_cast<int32>(fActions.size()) - 1; i > index; i--) {
		right -= _ActionWidth(fActions[i])
			+ roundf((fActions[i - 1].style == ACTION_LINK ? 12 : 6) * u);
	}
	float width = _ActionWidth(fActions[index]);
	return BRect(right - width, top, right, top + height - 1);
}


int32
AppRowItem::ActionAt(BView* owner, BPoint where, BRect frame) const
{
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
	float side = list->Catalog() != NULL ? 40 : 32;
	fIcon = StoreCatalog::Icon(*list->StoreModel(), fPackageName, roundf(side * unit()));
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
		// td: 7 above and under; the 28 high buttons
		float text = line_height(bold);
		if (!fLine.IsEmpty())
			text += line_height(small);
		if (!fLineNote.IsEmpty())
			text += line_height(small);
		float least = std::max(roundf(28 * u), icons ? roundf(32 * u) : 0);
		height = std::max(least, text) + roundf(14 * u);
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
	for (size_t i = 0; i < fActions.size(); i++) {
		BRect button = _ActionFrame(owner, frame, i);
		const Action& action = fActions[i];
		const BFont& font = action.style == ACTION_PLAIN ? plain : bold;
		rgb_color ink = ui_color(B_CONTROL_TEXT_COLOR);
		if (action.style == ACTION_ACCENT) {
			// .acc: the accent, round only under R5 Modern
			float radius = store_corner(BAppearanceKit::B_THEME_CORNER_CONTROL);
			owner->SetHighColor(ui_color(B_STATUS_BAR_COLOR));
			owner->FillRoundRect(button, radius, radius);
			ink = make_color(255, 255, 255);
		} else if (action.style == ACTION_LINK) {
			// .iupd: accent text, no frame
			ink = ui_color(B_STATUS_BAR_COLOR);
		} else {
			// .btn: the control look's own button, square or round as the
			// look draws it
			rgb_color buttonBase = ui_color(B_CONTROL_BACKGROUND_COLOR);
			BRect rect(button);
			be_control_look->DrawButtonFrame(owner, rect, frame, buttonBase, base);
			be_control_look->DrawButtonBackground(owner, rect, frame, buttonBase);
		}
		owner->SetFont(&font);
		owner->SetHighColor(ink);
		owner->SetDrawingMode(B_OP_OVER);
		float labelWidth = font.StringWidth(action.label.String());
		font_height height;
		font.GetHeight(&height);
		owner->DrawString(action.label.String(),
			BPoint(roundf(button.left + (button.Width() + 1 - labelWidth) / 2),
				roundf((button.top + button.bottom + height.ascent - height.descent) / 2)));
	}
	(void)u;
}


/*!	The first two screenshots, 118 by 70, 6 apart, cut to fit from the top
	(the mockup's .res .shots). One that is not here yet is asked for.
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
	float radius = store_corner(BAppearanceKit::B_THEME_CORNER_CONTROL) > 0
		? roundf(5 * u) : 0;
	rgb_color line = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT);
	int32 count = 0;
	if (app->package->ScreenshotInfo().IsSet())
		count = app->package->ScreenshotInfo()->Count();
	for (int32 i = 0; i < 2; i++) {
		BRect frame(left, top, left + width - 1, top + height - 1);
		left += width + roundf(6 * u);
		if (frame.right > area.right)
			break;
		// a lone screenshot shows twice, as in the mockup's rows
		int32 index = count > 1 ? i : 0;
		const BBitmap* picture = NULL;
		if (count > 0) {
			ScreenshotCoordinate coordinate = StoreCatalog::Screenshot(app->package, index);
			picture = list->Catalog()->Picture(coordinate);
			if (picture == NULL && coordinate.IsValid())
				list->WantScreenshot(coordinate);
		}
		owner->SetHighColor(line);
		owner->FillRoundRect(frame, radius, radius);
		BRect inner = frame.InsetByCopy(1, 1);
		owner->SetHighColor(mix_color(base, ui_color(B_STATUS_BAR_COLOR), 45));
		owner->FillRoundRect(inner, std::max(0.0f, radius - 1), std::max(0.0f, radius - 1));
		if (picture != NULL)
			store_draw_cover(owner, picture, inner);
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
	bool quietColumns = list != NULL && list->QuietColumns();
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
	if (table)
		right = frame.right - roundf(list->ActionsWidth() * u);
	else if (shots)
		right = frame.right - roundf(90 * u);
	else if (!fActions.empty())
		right = _ActionFrame(owner, frame, 0).left - roundf(12 * u);
	_DrawActions(owner, frame, base);

	float left = frame.left + roundf((table || shots ? 8 : 10) * u);
	float iconSide = shots ? roundf(40 * u) : roundf(32 * u);

	// the columns: in a table left-aligned at their widths, otherwise
	// right-aligned before the buttons
	owner->SetFont(&plain);
	if (table) {
		float columnLeft = right;
		for (size_t i = 0; i < fColumns.size(); i++)
			columnLeft -= roundf(fColumns[i].width * u);
		float x = columnLeft;
		font_height height;
		plain.GetHeight(&height);
		float baseline = roundf((head.top + head.bottom + height.ascent - height.descent) / 2);
		for (size_t i = 0; i < fColumns.size(); i++) {
			float width = roundf(fColumns[i].width * u);
			BString columnText(fColumns[i].text);
			owner->TruncateString(&columnText, B_TRUNCATE_END,
				std::max(0.0f, width - roundf(16 * u)));
			owner->SetHighColor(quietColumns || fDimmed ? sub : text);
			owner->DrawString(columnText.String(), BPoint(x + roundf(8 * u), baseline));
			x += width;
		}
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
	float textHeight = line_height(bold);
	if (shots) {
		textHeight += line_height(small);
		if (fMadeForR5)
			textHeight += line_height(small);
	} else if (table) {
		if (!fLine.IsEmpty())
			textHeight += line_height(small);
		if (!fLineNote.IsEmpty())
			textHeight += line_height(small);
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
	float baseline = top + ascent_of(bold);
	draw_matches(owner, bold, title, BPoint(textLeft, baseline), fMatch, base, IsSelected());
	owner->SetHighColor(text);
	owner->DrawString(title.String(), BPoint(textLeft, baseline));
	if (fMadeForR5 && !shots) {
		store_draw_faint_label(owner, label.String(),
			BPoint(textLeft + bold.StringWidth(title.String()) + roundf(8 * u), baseline),
			base);
	}
	float y = top + line_height(bold);

	// the line and its note
	const BFont& lineFont = table || shots ? small : plain;
	if (!fLine.IsEmpty()) {
		owner->SetFont(&lineFont);
		BString line(fLine);
		owner->TruncateString(&line, B_TRUNCATE_END, textWidth);
		draw_matches(owner, lineFont, line, BPoint(textLeft, y + ascent_of(lineFont)), fMatch,
			base, IsSelected());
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
	fContextMenu(false),
	fOpensApp(true),
	fActionsWidth(0),
	fIconsShown(true),
	fQuietColumns(false),
	fWantPosted(false),
	fOpenIndex(-1)
{
}


void
AppListView::SetTable(float actionsWidth)
{
	fActionsWidth = std::max(0.0f, actionsWidth);
}


float
AppListView::ActionsWidth() const
{
	return fActionsWidth;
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
AppListView::SetShowsScreenshots(StoreCatalog* catalog)
{
	fCatalog = catalog;
}


StoreCatalog*
AppListView::Catalog() const
{
	return fCatalog;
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
	(void)coordinate;
	if (fCatalog != NULL)
		Invalidate();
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
		int32 action = item->ActionAt(this, where, ItemFrame(index));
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
