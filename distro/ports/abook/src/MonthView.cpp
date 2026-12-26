/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A month, with what is planned in it.
 */


#include "MonthView.h"

#include <Catalog.h>
#include <DateFormat.h>
#include <Window.h>

#include <R5UI.h>

#include <math.h>

#include <algorithm>

#include "ABook.h"
#include "WindowParts.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MonthView"


static const int32 kDays = 7;


// 0 for Sunday, as weekday() has it.
static int32
first_weekday()
{
	BWeekday first = B_WEEKDAY_MONDAY;
	BDateFormat().GetStartOfWeek(&first);
	return first % kDays;
}


MonthView::MonthView()
	:
	BView("month", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE
		| B_NAVIGABLE | B_PULSE_NEEDED),
	fAppointments(NULL),
	fDay(day_of_time(time(NULL))),
	fToday(fDay),
	fFirst(0),
	fRows(5),
	fHover(-1)
{
	SetExplicitMinSize(BSize(px(350), px(300)));
	SetViewColor(B_TRANSPARENT_COLOR);
	SetDay(fDay);
}


void
MonthView::SetAppointments(const Appointments* appointments)
{
	fAppointments = appointments;
	Invalidate();
}


void
MonthView::SetDay(const Day& day)
{
	fDay = day;
	const Day first = { day.year, day.month, 1 };
	const int32 before = (weekday(first) - first_weekday() + kDays) % kDays;
	fFirst = day_number(first) - before;
	fRows = (before + days_in_month(day.year, day.month) + kDays - 1) / kDays;
	fHover = -1;
	Invalidate();
}


void
MonthView::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetFont(be_plain_font);
}


float
MonthView::_HeaderHeight() const
{
	return px(24);
}


BRect
MonthView::_Cell(int32 index) const
{
	const BRect bounds = Bounds();
	const float top = _HeaderHeight();
	const float width = (bounds.Width() + 1) / kDays;
	const float height = (bounds.Height() + 1 - top) / fRows;
	const int32 column = index % kDays;
	const int32 row = index / kDays;
	return BRect(floorf(column * width), top + floorf(row * height),
		floorf((column + 1) * width) - 1,
		top + floorf((row + 1) * height) - 1);
}


int32
MonthView::_CellAt(BPoint where) const
{
	for (int32 i = 0; i < fRows * kDays; i++) {
		if (_Cell(i).Contains(where))
			return i;
	}
	return -1;
}


void
MonthView::Draw(BRect updateRect)
{
	const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	SetHighColor(background);
	FillRect(updateRect);

	font_height height;
	GetFontHeight(&height);
	SetHighColor(quiet(B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR));
	SetDrawingMode(B_OP_OVER);
	for (int32 i = 0; i < kDays; i++) {
		const BRect cell = _Cell(i);
		const BString name = day_text(day_of_number(fFirst + i), "EEE");
		DrawString(name, BPoint(
			cell.left + roundf((cell.Width() - StringWidth(name)) / 2),
			roundf((_HeaderHeight() + height.ascent - height.descent) / 2)));
	}
	for (int32 i = 0; i < fRows * kDays; i++) {
		if (_Cell(i).Intersects(updateRect))
			_DrawCell(i);
	}
}


void
MonthView::_DrawCell(int32 index)
{
	const Day day = day_of_number(fFirst + index);
	const BRect cell = _Cell(index);
	const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	const rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	const rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	const bool inMonth = day.month == fDay.month;
	const bool selected = day == fDay;

	PushState();
	SetDrawingMode(B_OP_COPY);
	rgb_color fill = background;
	if (selected)
		fill = mix_color(background, accent, IsFocus() ? 60 : 40);
	else if (index == fHover)
		fill = mix_color(background, accent, 20);
	SetHighColor(fill);
	FillRect(cell);
	SetHighColor(mix_color(background, text, 34));
	StrokeLine(cell.LeftTop(), cell.RightTop());
	if (index % kDays != 0)
		StrokeLine(cell.LeftTop(), cell.LeftBottom());

	font_height height;
	GetFontHeight(&height);
	const float line = ceilf(height.ascent + height.descent);
	BString number;
	number << day.day;
	const float side = line + px(4);
	const BRect circle(cell.left + px(4), cell.top + px(3),
		cell.left + px(4) + side, cell.top + px(3) + side);
	if (day == fToday) {
		SetHighColor(accent);
		r5_fill_ellipse(this, circle);
		SetHighColor(r5_label_color_on(accent));
	} else {
		SetHighColor(inMonth ? text : mix_color(background, text, 90));
	}
	SetDrawingMode(B_OP_OVER);
	DrawString(number, BPoint(
		circle.left + roundf((circle.Width() - StringWidth(number)) / 2),
		roundf(circle.top
			+ (circle.Height() + height.ascent - height.descent) / 2)));

	const std::vector<size_t> found = fAppointments != NULL
		? on_day(*fAppointments, day) : std::vector<size_t>();
	const float step = line + px(4);
	const float top = circle.bottom + px(3);
	const int32 room = std::max((int32)0,
		(int32)floorf((cell.bottom - top) / step));
	const int32 count = (int32)found.size();
	// The last line says how many there are more.
	const int32 shown = count <= room ? count : room - 1;
	for (int32 i = 0; i < shown; i++) {
		const Appointment& appointment = (*fAppointments)[found[i]];
		const BRect chip(cell.left + px(3), top + i * step,
			cell.right - px(3), top + (i + 1) * step - px(2));
		const rgb_color color = kColors[appointment.color % kColorCount];
		SetHighColor(inMonth ? color : mix_color(background, color, 120));
		const float radius = px(4);
		r5_fill_round_rect(this, chip, radius, radius);
		BString label(appointment.text.c_str());
		label.ReplaceAll('\n', ' ');
		if (!appointment.allDay)
			label << " " << time_text(appointment);
		TruncateString(&label, B_TRUNCATE_END, chip.Width() - px(8));
		SetHighColor(255, 255, 255);
		SetDrawingMode(B_OP_OVER);
		DrawString(label, BPoint(chip.left + px(4), roundf(chip.top
			+ (chip.Height() + height.ascent - height.descent) / 2)));
	}
	if (count > room && room > 0) {
		BString more("+");
		more << count - std::max((int32)0, shown);
		SetHighColor(quiet(B_DOCUMENT_BACKGROUND_COLOR,
			B_DOCUMENT_TEXT_COLOR));
		DrawString(more, BPoint(cell.left + px(7),
			top + (room - 1) * step + height.ascent + px(1)));
	}
	PopState();
}


void
MonthView::_Choose(const Day& day)
{
	if (day == fDay || !is_valid(day))
		return;
	BMessage chosen(kMsgSelectDay);
	chosen.AddInt32("day", day_number(day));
	Window()->PostMessage(&chosen);
}


void
MonthView::MouseDown(BPoint where)
{
	MakeFocus(true);
	const int32 index = _CellAt(where);
	if (index < 0)
		return;
	const Day day = day_of_number(fFirst + index);
	const BMessage* const message = Window()->CurrentMessage();
	if (day == fDay && message != NULL
		&& message->GetInt32("clicks", 1) == 2) {
		Window()->PostMessage(kMsgNew);
		return;
	}
	_Choose(day);
}


void
MonthView::MouseMoved(BPoint where, uint32 transit, const BMessage* dragged)
{
	const int32 index = transit == B_EXITED_VIEW ? -1 : _CellAt(where);
	if (index == fHover)
		return;
	if (fHover >= 0)
		Invalidate(_Cell(fHover));
	fHover = index;
	if (fHover >= 0)
		Invalidate(_Cell(fHover));
}


void
MonthView::KeyDown(const char* bytes, int32 count)
{
	const int32 number = day_number(fDay);
	switch (bytes[0]) {
		case B_LEFT_ARROW:
			_Choose(day_of_number(number - 1));
			break;
		case B_RIGHT_ARROW:
			_Choose(day_of_number(number + 1));
			break;
		case B_UP_ARROW:
			_Choose(day_of_number(number - kDays));
			break;
		case B_DOWN_ARROW:
			_Choose(day_of_number(number + kDays));
			break;
		case B_PAGE_UP:
			_Choose(add_months(fDay, -1));
			break;
		case B_PAGE_DOWN:
			_Choose(add_months(fDay, 1));
			break;
		case B_HOME:
			_Choose(day_of_time(time(NULL)));
			break;
		case B_ENTER:
			Window()->PostMessage(kMsgNew);
			break;
		default:
			BView::KeyDown(bytes, count);
			break;
	}
}


void
MonthView::MakeFocus(bool focus)
{
	BView::MakeFocus(focus);
	Invalidate();
}


void
MonthView::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	BView::MessageReceived(message);
}


void
MonthView::Pulse()
{
	const Day today = day_of_time(time(NULL));
	if (today == fToday)
		return;
	fToday = today;
	Invalidate();
}
