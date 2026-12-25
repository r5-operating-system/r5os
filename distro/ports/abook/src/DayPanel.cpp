/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One day: the date, and a card for each appointment.
 */


#include "DayPanel.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextView.h>
#include <Window.h>

#include <Card.h>
#include <R5Icons.h>
#include <R5IconView.h>
#include <R5UI.h>

#include <algorithm>

#include "ABook.h"
#include "WindowParts.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DayPanel"


using namespace BAppearanceKit;


// The layout gives every card the height it needs, also below the lower edge.
// This says how far that goes, so that the scroll bar can show the rest.
class Sheet : public BGroupView {
public:
	Sheet()
		:
		BGroupView(B_VERTICAL, 0)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	}

	virtual BSize MinSize()
	{
		return BSize(px(100), px(60));
	}

	virtual void DoLayout()
	{
		BGroupView::DoLayout();
		BScrollBar* const bar = ScrollBar(B_VERTICAL);
		const int32 count = GroupLayout()->CountItems();
		if (bar == NULL || count == 0)
			return;
		const float height = GroupLayout()->ItemAt(count - 1)->Frame().bottom;
		const float shown = Bounds().Height();
		bar->SetRange(0, std::max(0.0f, height - shown));
		bar->SetProportion(height > 0 ? std::min(1.0f, shown / height) : 1);
		bar->SetSteps(px(20), std::max(px(20), shown - px(20)));
	}
};


// The text goes on on the next line. A click is for the card.
class CardText : public BTextView {
public:
	CardText(const char* text)
		:
		BTextView("text", be_bold_font, NULL, B_WILL_DRAW)
	{
		MakeEditable(false);
		MakeSelectable(false);
		SetWordWrap(true);
		SetInsets(0, 0, 0, 0);
		// BTextView fills behind its text with the low color.
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		const rgb_color ink = ui_color(B_DOCUMENT_TEXT_COLOR);
		SetFontAndColor(be_bold_font, B_FONT_ALL, &ink);
		SetText(text);
		SetExplicitMinSize(BSize(px(60), B_SIZE_UNSET));
	}

	virtual void MouseDown(BPoint where)
	{
		if (Parent() != NULL)
			Parent()->MouseDown(ConvertToParent(where));
	}

	virtual void MouseMoved(BPoint where, uint32 transit,
		const BMessage* dragged)
	{
	}
};


class AppointmentCard : public BCard {
public:
	AppointmentCard(const Appointment& appointment)
		:
		BCard("appointment", B_CARD_DOCUMENT),
		fEdit(kMsgEditOne)
	{
		BMessage fields;
		add_appointment(fields, appointment);
		fEdit.AddMessage("appointment", &fields);
	}

	virtual void MouseDown(BPoint where)
	{
		Window()->PostMessage(&fEdit);
	}

private:
	BMessage fEdit;
};


static BStringView*
line_view(const char* text)
{
	BStringView* const line = new BStringView(NULL, text);
	line->SetHighColor(quiet(B_DOCUMENT_BACKGROUND_COLOR,
		B_DOCUMENT_TEXT_COLOR));
	line->SetTruncation(B_TRUNCATE_END);
	line->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	line->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return line;
}


DayPanel::DayPanel()
	:
	BGroupView(B_VERTICAL, 0)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	BFont large(be_bold_font);
	large.SetSize(be_plain_font->Size() * 2.2f);
	fNumber = new BStringView("number", "");
	fNumber->SetFont(&large);
	fName = new BStringView("name", "");
	fName->SetTruncation(B_TRUNCATE_END);
	fName->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	fSheet = new Sheet;
	fSheet->GroupLayout()->SetInsets(px(14), px(2), px(14), px(14));
	fSheet->GroupLayout()->SetSpacing(px(8));
	BLayoutBuilder::Group<>(this)
		.AddGroup(B_VERTICAL, 0, 0)
			.SetInsets(px(14), px(10), px(14), px(10))
			.Add(fNumber)
			.Add(fName)
			.End()
		.Add(new BScrollView("day scroll", fSheet, 0, false, true,
			B_NO_BORDER));
	SetExplicitMinSize(BSize(px(210), B_SIZE_UNSET));
	SetExplicitMaxSize(BSize(px(210), B_SIZE_UNSET));
}


void
DayPanel::ShowDay(const Day& day, const Appointments& appointments)
{
	BString number;
	number << day.day;
	fNumber->SetText(number);
	fName->SetText(day_text(day, "EEEE, MMMM"));
	fName->SetHighColor(quiet(B_PANEL_BACKGROUND_COLOR, B_PANEL_TEXT_COLOR));

	while (BView* const child = fSheet->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	while (fSheet->GroupLayout()->CountItems() > 0)
		delete fSheet->GroupLayout()->RemoveItem((int32)0);

	const std::vector<size_t> found = on_day(appointments, day);
	for (size_t i = 0; i < found.size(); i++) {
		const Appointment& appointment = appointments[found[i]];
		AppointmentCard* const card = new AppointmentCard(appointment);
		BString when(time_text(appointment));
		if (appointment.repeat != kOnce) {
			when << ", ";
			// "All day, every year"
			when << repeat_text(appointment.repeat).ToLower();
		}
		BLayoutBuilder::Group<> builder(card, B_VERTICAL, px(3));
		builder.SetInsets(px(12), px(9), px(12), px(9));
		builder.Add(new CardText(appointment.text.c_str()))
			.Add(line_view(when));
		if (appointment.remind != kNoReminder) {
			BBitmap* const clock = r5_glyph_bitmap(R5_GLYPH_CLOCK, px(13),
				quiet(B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR));
			BIconView* const icon = new BIconView("clock");
			icon->SetIcon(clock);
			delete clock;
			builder.AddGroup(B_HORIZONTAL, px(5), 0)
				.Add(icon)
				.Add(line_view(reminder_text(appointment.remind)));
		}
		fSheet->GroupLayout()->AddView(card, 0);
	}
	if (found.empty()) {
		BStringView* const empty = line_view(
			B_TRANSLATE("Nothing planned"));
		empty->SetHighColor(quiet(B_PANEL_BACKGROUND_COLOR,
			B_PANEL_TEXT_COLOR));
		fSheet->GroupLayout()->AddView(empty, 0);
	}
	BLayoutBuilder::Group<>(fSheet).AddGlue();
	if (BScrollBar* const bar = fSheet->ScrollBar(B_VERTICAL))
		bar->SetValue(0);
}
