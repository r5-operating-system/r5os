/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The photos of a camera, a heading for each day.
 */


#include "PhotoGrid.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <DateFormat.h>
#include <ScrollBar.h>
#include <Shape.h>
#include <StringFormat.h>
#include <Window.h>

#include <R5Icons.h>
#include <R5UI.h>
#include <Themes.h>

#include <math.h>

#include <algorithm>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PhotoGrid"


using namespace BAppearanceKit;


static const float kInset = 14;
static const float kGap = 8;
static const float kHeading = 34;
static const float kEmptyIcon = 48;


float
px(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


PhotoGrid::PhotoGrid()
	:
	BView("photos", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE),
	fHeight(0),
	fFocus(-1),
	fAnchor(-1)
{
	SetViewColor(B_TRANSPARENT_COLOR);
	SetExplicitMinSize(BSize(px(320), px(220)));
}


PhotoGrid::~PhotoGrid()
{
}


BSize
PhotoGrid::ThumbnailSize()
{
	return BSize(px(120) - 1, px(90) - 1);
}


void
PhotoGrid::Clear()
{
	fItems.clear();
	fFocus = -1;
	fAnchor = -1;
	_Arrange();
	_Changed();
}


void
PhotoGrid::AddPhotos(const std::vector<Photo>& photos,
	const std::set<std::string>& copied)
{
	for (const Photo& photo : photos) {
		Item item;
		item.photo = photo;
		item.copied = copied.count(copied_key(photo)) != 0;
		item.selected = !item.copied;
		item.gone = false;
		fItems.push_back(std::move(item));
	}
	_Arrange();
	_Changed();
}


void
PhotoGrid::SetThumbnail(int32 index, BBitmap* bitmap)
{
	if (index < 0 || index >= (int32)fItems.size()) {
		delete bitmap;
		return;
	}
	fItems[index].thumbnail.reset(bitmap);
	const auto found = std::find(fOrder.begin(), fOrder.end(), index);
	if (found != fOrder.end())
		Invalidate(_Frame(found - fOrder.begin()));
}


void
PhotoGrid::SetCopied(int32 index)
{
	if (index < 0 || index >= (int32)fItems.size())
		return;
	fItems[index].copied = true;
	fItems[index].selected = false;
	_Arrange();
	_Changed();
}


void
PhotoGrid::RemovePhoto(int32 index)
{
	if (index < 0 || index >= (int32)fItems.size())
		return;
	// The numbers of the others stay: the camera's thread has them too.
	fItems[index].gone = true;
	fItems[index].selected = false;
	fItems[index].thumbnail.reset();
	fFocus = -1;
	fAnchor = -1;
	_Arrange();
	_Changed();
}


void
PhotoGrid::SetEmptyText(const char* title, const char* text)
{
	fEmptyTitle = title;
	fEmptyText = text;
	if (fOrder.empty())
		Invalidate();
}


const Photo*
PhotoGrid::PhotoAt(int32 index) const
{
	return index >= 0 && index < (int32)fItems.size()
		? &fItems[index].photo : NULL;
}


int32
PhotoGrid::CountPhotos() const
{
	return (int32)fOrder.size();
}


bool
PhotoGrid::HasFilm() const
{
	return HasFilm(fOrder);
}


bool
PhotoGrid::HasFilm(const std::vector<int32>& indices) const
{
	return std::any_of(indices.begin(), indices.end(), [this](int32 index) {
		const Photo* const photo = PhotoAt(index);
		return photo != NULL && photo->isFilm;
	});
}


std::vector<int32>
PhotoGrid::Selected() const
{
	std::vector<int32> selected;
	for (const int32 index : fOrder) {
		if (fItems[index].selected)
			selected.push_back(index);
	}
	return selected;
}


bool
PhotoGrid::IsCopied(int32 index) const
{
	return index >= 0 && index < (int32)fItems.size() && fItems[index].copied;
}


void
PhotoGrid::SelectAll()
{
	for (const int32 index : fOrder)
		fItems[index].selected = true;
	_Changed();
}


void
PhotoGrid::SelectNew()
{
	for (const int32 index : fOrder)
		fItems[index].selected = !fItems[index].copied;
	_Changed();
}


void
PhotoGrid::SelectNone()
{
	for (const int32 index : fOrder)
		fItems[index].selected = false;
	_Changed();
}


void
PhotoGrid::_Changed()
{
	Invalidate();
	if (Window() != NULL)
		Window()->PostMessage(kMsgSelectionChanged);
}


// #pragma mark - places


static BString
day_title(time_t taken)
{
	const int day = day_number(taken);
	if (day == 0)
		return B_TRANSLATE("Without a date");
	const time_t now = time(NULL);
	if (day == day_number(now))
		return B_TRANSLATE("Today");
	BString text;
	BDateFormat().Format(text, taken, B_FULL_DATE_FORMAT);
	return text;
}


void
PhotoGrid::_Arrange()
{
	fOrder.clear();
	for (size_t i = 0; i < fItems.size(); i++) {
		if (!fItems[i].gone)
			fOrder.push_back((int32)i);
	}
	std::stable_sort(fOrder.begin(), fOrder.end(),
		[this](int32 one, int32 other) {
			const time_t first = fItems[one].photo.taken;
			const time_t second = fItems[other].photo.taken;
			const int firstDay = day_number(first);
			const int secondDay = day_number(second);
			return firstDay != secondDay ? firstDay > secondDay
				: first < second;
		});

	fDays.clear();
	const int32 columns = _Columns();
	float top = 0;
	for (size_t i = 0; i < fOrder.size();) {
		const time_t taken = fItems[fOrder[i]].photo.taken;
		Day day;
		day.first = i;
		int32 copied = 0;
		bool film = false;
		while (i < fOrder.size() && day_number(
				fItems[fOrder[i]].photo.taken) == day_number(taken)) {
			copied += fItems[fOrder[i]].copied ? 1 : 0;
			film = film || fItems[fOrder[i]].photo.isFilm;
			i++;
		}
		day.count = i - day.first;
		day.top = top;
		day.title = day_title(taken);
		BStringFormat(film
			? B_TRANSLATE("{0, plural,one{1 item}other{# items}}")
			: B_TRANSLATE("{0, plural,one{1 photo}other{# photos}}"))
			.Format(day.summary, (int64)day.count);
		if (copied == (int32)day.count)
			day.summary << ", " << B_TRANSLATE("already copied");
		const int32 rows = ((int32)day.count + columns - 1) / columns;
		top += px(kHeading) + rows * _Step(B_VERTICAL);
		fDays.push_back(day);
	}
	fHeight = top > 0 ? top + px(kInset) - px(kGap) : 0;
	_UpdateScrollBar();
}


void
PhotoGrid::_UpdateScrollBar()
{
	BScrollBar* const bar = ScrollBar(B_VERTICAL);
	if (bar == NULL)
		return;
	const float shown = Bounds().Height() + 1;
	bar->SetRange(0, std::max(0.0f, fHeight - shown));
	bar->SetProportion(fHeight > 0 ? std::min(1.0f, shown / fHeight) : 1);
	bar->SetSteps(px(30), std::max(px(30), shown - _Step(B_VERTICAL)));
}


float
PhotoGrid::_Step(orientation direction) const
{
	const BSize size = ThumbnailSize();
	return (direction == B_VERTICAL ? size.height : size.width) + 1
		+ px(kGap);
}


int32
PhotoGrid::_Columns() const
{
	return std::max((int32)1, (int32)floorf((Bounds().Width() + 1
		- 2 * px(kInset) + px(kGap)) / _Step(B_HORIZONTAL)));
}


BRect
PhotoGrid::_Frame(size_t place) const
{
	for (const Day& day : fDays) {
		if (place >= day.first + day.count)
			continue;
		const int32 columns = _Columns();
		const int32 number = (int32)(place - day.first);
		const BSize size = ThumbnailSize();
		const BPoint corner(
			px(kInset) + (number % columns) * _Step(B_HORIZONTAL),
			day.top + px(kHeading) + (number / columns) * _Step(B_VERTICAL));
		return BRect(corner, size);
	}
	return BRect();
}


int32
PhotoGrid::_PlaceAt(BPoint where) const
{
	for (size_t i = 0; i < fOrder.size(); i++) {
		if (_Frame(i).Contains(where))
			return (int32)i;
	}
	return -1;
}


const PhotoGrid::Day*
PhotoGrid::_DayAt(BPoint where) const
{
	for (auto day = fDays.begin(); day != fDays.end(); day++) {
		if (where.y >= day->top && where.y < day->top + px(kHeading))
			return &*day;
	}
	return NULL;
}


// #pragma mark - drawing


void
PhotoGrid::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetFont(be_plain_font);
	_Arrange();
}


void
PhotoGrid::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_Arrange();
	Invalidate();
}


void
PhotoGrid::Draw(BRect updateRect)
{
	const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	const rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	SetHighColor(background);
	FillRect(updateRect);
	if (fOrder.empty()) {
		_DrawEmpty();
		return;
	}
	font_height height;
	GetFontHeight(&height);
	for (const Day& day : fDays) {
		const BRect heading(0, day.top, Bounds().right,
			day.top + px(kHeading) - 1);
		if (heading.Intersects(updateRect)) {
			const float baseline = heading.bottom - px(8) - height.descent;
			SetDrawingMode(B_OP_OVER);
			SetFont(be_bold_font);
			SetHighColor(text);
			DrawString(day.title, BPoint(px(kInset), baseline));
			const float width = StringWidth(day.title);
			SetFont(be_plain_font);
			SetHighColor(mix_color(background, text, 150));
			DrawString(day.summary, BPoint(px(kInset) + width + px(8),
				baseline));
		}
		for (size_t i = day.first; i < day.first + day.count; i++) {
			if (_Frame(i).InsetByCopy(-px(4), -px(4)).Intersects(updateRect))
				_DrawPhoto(i);
		}
	}
}


// Makes a picture round: the corners get the color behind it.
static void
cover_corners(BView* view, BRect frame, float radius)
{
	// how far the arm of a quarter of a circle is from the corner
	const float arm = radius * 0.448f;
	const BPoint corners[] = { frame.LeftTop(), frame.RightTop(),
		frame.LeftBottom(), frame.RightBottom() };
	for (const BPoint& corner : corners) {
		const float x = corner.x == frame.left ? 1 : -1;
		const float y = corner.y == frame.top ? 1 : -1;
		BPoint curve[] = { BPoint(corner.x + x * arm, corner.y),
			BPoint(corner.x, corner.y + y * arm),
			BPoint(corner.x, corner.y + y * radius) };
		BShape shape;
		shape.MoveTo(corner);
		shape.LineTo(BPoint(corner.x + x * radius, corner.y));
		shape.BezierTo(curve);
		shape.Close();
		view->MovePenTo(B_ORIGIN);
		view->FillShape(&shape);
	}
}


void
PhotoGrid::_DrawPhoto(size_t place)
{
	const Item& item = fItems[fOrder[place]];
	const BRect frame = _Frame(place);
	const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	const rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	const rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	const float radius = theme_corner_radius(B_THEME_CORNER_CONTROL);

	PushState();
	SetDrawingMode(B_OP_COPY);
	if (item.thumbnail != NULL) {
		DrawBitmap(item.thumbnail.get(), item.thumbnail->Bounds(), frame);
		if (radius > 0) {
			SetHighColor(background);
			cover_corners(this, frame, radius);
		}
	} else {
		SetHighColor(mix_color(background, text, 24));
		r5_fill_round_rect(this, frame, radius, radius);
		SetDrawingMode(B_OP_OVER);
		SetHighColor(mix_color(background, text, 150));
		BString name(item.photo.name.c_str());
		TruncateString(&name, B_TRUNCATE_MIDDLE, frame.Width() - px(12));
		font_height height;
		GetFontHeight(&height);
		DrawString(name, BPoint(
			roundf(frame.left + (frame.Width() - StringWidth(name)) / 2),
			roundf(frame.top
				+ (frame.Height() + height.ascent - height.descent) / 2)));
	}
	if (item.copied && !item.selected) {
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
		rgb_color veil = background;
		veil.alpha = 128;
		SetHighColor(veil);
		FillRect(frame);
	}
	if (item.photo.isFilm) {
		// "MOV" at the lower right
		const size_t dot = item.photo.name.rfind('.');
		BString kind(item.photo.name.c_str() + dot + 1);
		kind.ToUpper();
		BFont small(be_plain_font);
		small.SetSize(be_plain_font->Size() * 0.85f);
		SetFont(&small);
		font_height height;
		small.GetHeight(&height);
		const float width = StringWidth(kind) + px(10);
		const float line = ceilf(height.ascent + height.descent) + px(2);
		const BRect label(frame.right - px(5) - width,
			frame.bottom - px(5) - line, frame.right - px(5),
			frame.bottom - px(5));
		SetDrawingMode(B_OP_COPY);
		SetHighColor(40, 40, 40);
		r5_fill_round_rect(this, label, line / 2, line / 2);
		SetDrawingMode(B_OP_OVER);
		SetHighColor(255, 255, 255);
		DrawString(kind, BPoint(label.left + px(5),
			label.top + px(1) + height.ascent));
		SetFont(be_plain_font);
	}
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	if (item.selected) {
		SetHighColor(accent);
		SetPenSize(px(3));
		StrokeRoundRect(frame.InsetByCopy(px(1), px(1)), radius, radius);
		const float side = px(20);
		const BRect mark(frame.right - side - px(6), frame.top + px(6),
			frame.right - px(6), frame.top + px(6) + side);
		r5_fill_ellipse(this, mark);
		SetHighColor(r5_label_color_on(accent));
		SetPenSize(px(2));
		SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
		const BPoint corner = mark.LeftTop();
		const BPoint middle(corner.x + side * 0.43f, corner.y + side * 0.68f);
		StrokeLine(BPoint(corner.x + side * 0.28f, corner.y + side * 0.52f),
			middle);
		StrokeLine(middle, BPoint(corner.x + side * 0.72f,
			corner.y + side * 0.34f));
	}
	if ((int32)place == fFocus && IsFocus() && Window()->IsActive()) {
		SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
		SetPenSize(1);
		StrokeRoundRect(frame.InsetByCopy(-px(3), -px(3)), radius + px(3),
			radius + px(3));
	}
	PopState();
}


void
PhotoGrid::_DrawEmpty()
{
	const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	const rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	const BRect bounds = Bounds();
	const rgb_color quiet = mix_color(background, text, 150);
	float top = roundf(bounds.top + bounds.Height() * 0.32f);
	const std::unique_ptr<BBitmap> icon(r5_glyph_bitmap(R5_GLYPH_IMAGE,
		px(kEmptyIcon), quiet));
	if (icon != NULL) {
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(icon.get(), BPoint(roundf(bounds.left
			+ (bounds.Width() - icon->Bounds().Width()) / 2), top));
		top += icon->Bounds().Height() + px(12);
	}
	SetDrawingMode(B_OP_OVER);
	const BString* const lines[] = { &fEmptyTitle, &fEmptyText };
	for (size_t i = 0; i < B_COUNT_OF(lines); i++) {
		SetFont(i == 0 ? be_bold_font : be_plain_font);
		SetHighColor(i == 0 ? text : quiet);
		BString line(*lines[i]);
		TruncateString(&line, B_TRUNCATE_END, bounds.Width() - px(20));
		font_height height;
		GetFontHeight(&height);
		top += ceilf(height.ascent);
		DrawString(line, BPoint(roundf(bounds.left
			+ (bounds.Width() - StringWidth(line)) / 2), top));
		top += ceilf(height.descent) + px(6);
	}
	SetFont(be_plain_font);
}


// #pragma mark - choosing


void
PhotoGrid::_Select(size_t first, size_t last, bool select)
{
	for (size_t i = first; i <= last && i < fOrder.size(); i++)
		fItems[fOrder[i]].selected = select;
	_Changed();
}


void
PhotoGrid::MouseDown(BPoint where)
{
	MakeFocus(true);
	const int32 place = _PlaceAt(where);
	if (place >= 0) {
		if ((modifiers() & B_SHIFT_KEY) != 0 && fAnchor >= 0) {
			_Select(std::min(place, fAnchor), std::max(place, fAnchor), true);
		} else {
			fAnchor = place;
			_Select(place, place, !fItems[fOrder[place]].selected);
		}
		fFocus = place;
		return;
	}
	const Day* const day = _DayAt(where);
	if (day == NULL)
		return;
	// The heading is for the whole day.
	bool all = true;
	for (size_t i = day->first; i < day->first + day->count; i++)
		all = all && fItems[fOrder[i]].selected;
	_Select(day->first, day->first + day->count - 1, !all);
}


void
PhotoGrid::_MoveTo(int32 place, bool extend)
{
	if (fOrder.empty())
		return;
	place = std::max((int32)0, std::min(place, (int32)fOrder.size() - 1));
	fFocus = place;
	if (extend && fAnchor >= 0)
		_Select(std::min(place, fAnchor), std::max(place, fAnchor), true);
	else
		fAnchor = place;
	const BRect frame = _Frame(place);
	const BRect bounds = Bounds();
	if (frame.top - px(kHeading) < bounds.top)
		ScrollTo(0, std::max(0.0f, frame.top - px(kHeading)));
	else if (frame.bottom + px(kInset) > bounds.bottom)
		ScrollTo(0, frame.bottom + px(kInset) - bounds.Height());
	Invalidate();
}


void
PhotoGrid::KeyDown(const char* bytes, int32 count)
{
	const bool extend = (modifiers() & B_SHIFT_KEY) != 0;
	BScrollBar* const bar = ScrollBar(B_VERTICAL);
	switch (bytes[0]) {
		case B_LEFT_ARROW:
			_MoveTo(fFocus - 1, extend);
			break;
		case B_RIGHT_ARROW:
			_MoveTo(fFocus + 1, extend);
			break;
		case B_UP_ARROW:
			_MoveTo(fFocus - _Columns(), extend);
			break;
		case B_DOWN_ARROW:
			_MoveTo(fFocus + (fFocus < 0 ? 1 : _Columns()), extend);
			break;
		case B_HOME:
			_MoveTo(0, extend);
			break;
		case B_END:
			_MoveTo((int32)fOrder.size() - 1, extend);
			break;
		case B_PAGE_UP:
		case B_PAGE_DOWN:
			if (bar != NULL) {
				float small;
				float large;
				bar->GetSteps(&small, &large);
				bar->SetValue(bar->Value()
					+ (bytes[0] == B_PAGE_UP ? -large : large));
			}
			break;
		case B_SPACE:
			if (fFocus >= 0 && fFocus < (int32)fOrder.size())
				_Select(fFocus, fFocus, !fItems[fOrder[fFocus]].selected);
			break;
		default:
			BView::KeyDown(bytes, count);
			break;
	}
}


void
PhotoGrid::MakeFocus(bool focus)
{
	BView::MakeFocus(focus);
	Invalidate();
}


void
PhotoGrid::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_SELECT_ALL:
			SelectAll();
			break;
		case B_COLORS_UPDATED:
			Invalidate();
			BView::MessageReceived(message);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}
