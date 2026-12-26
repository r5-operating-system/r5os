/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The windows to change an appointment and to see all of them.
 */


#include "SideWindows.h"

#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <DateTimeEdit.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>

#include <AccentButton.h>
#include <ChromeView.h>
#include <ColorDots.h>
#include <SummaryListView.h>
#include <TextField.h>

#include <algorithm>

#include "ABook.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SideWindows"


using namespace BAppearanceKit;


static const uint32 kMsgOK = 'abok';
static const uint32 kMsgDelete = 'abdl';
static const uint32 kMsgAllDay = 'abad';
static const uint32 kMsgChoice = 'abch';
static const uint32 kMsgChosen = 'abcn';

static const int32 kReminders[] = { kNoReminder, 0, 5, 15, 30, 60, 120,
	24 * 60, 2 * 24 * 60, 7 * 24 * 60 };


static void
add_choice(BMenu* menu, const char* label, int32 value, bool marked)
{
	BMessage* const message = new BMessage(kMsgChoice);
	message->AddInt32("value", value);
	BMenuItem* const item = new BMenuItem(label, message);
	item->SetMarked(marked);
	menu->AddItem(item);
}


static int32
chosen(BMenuField* field)
{
	const BMenuItem* const item = field->Menu()->FindMarked();
	return item != NULL ? item->Message()->GetInt32("value", 0) : 0;
}


static void
add_row(BGridLayout* grid, const char* label, BView* view)
{
	const int32 row = grid->CountRows();
	BStringView* const text = new BStringView(NULL, label);
	text->SetAlignment(B_ALIGN_RIGHT);
	text->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT,
		B_ALIGN_VERTICAL_CENTER));
	view->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_CENTER));
	grid->AddView(text, 0, row);
	grid->AddView(view, 1, row);
}


// #pragma mark - EditWindow


EditWindow::EditWindow(BWindow* main, const Appointment& appointment,
	bool isNew)
	:
	SideWindow(main, isNew
		? B_TRANSLATE("New appointment") : B_TRANSLATE("Appointment")),
	fAppointment(appointment),
	fNew(isNew)
{
	fText = new BTextField("text");
	fText->SetText(appointment.text.c_str());
	fText->SetPlaceholder(B_TRANSLATE("What is it?"));
	fText->SetExplicitMinSize(BSize(px(320), B_SIZE_UNSET));

	fDate = new BPrivate::DateEdit("date", 3, NULL);
	fTime = new BPrivate::TimeEdit("time", 4, NULL);
	fAllDay = new BCheckBox("all day", B_TRANSLATE("All day"),
		new BMessage(kMsgAllDay));
	fAllDay->SetValue(appointment.allDay ? B_CONTROL_ON : B_CONTROL_OFF);

	BPopUpMenu* const repeats = new BPopUpMenu("repeats");
	for (int32 i = kOnce; i < kRepeatCount; i++) {
		add_choice(repeats, repeat_text((repeat_kind)i), i,
			i == appointment.repeat);
	}
	fRepeat = new BMenuField("repeat", NULL, repeats);

	BPopUpMenu* const reminders = new BPopUpMenu("reminders");
	bool found = false;
	for (size_t i = 0; i < B_COUNT_OF(kReminders); i++) {
		found = found || kReminders[i] == appointment.remind;
		if (!found && kReminders[i] > appointment.remind) {
			// A-Book 1.1 had any number of minutes.
			found = true;
			add_choice(reminders, reminder_text(appointment.remind),
				appointment.remind, true);
		}
		add_choice(reminders, reminder_text(kReminders[i]), kReminders[i],
			kReminders[i] == appointment.remind);
	}
	if (!found) {
		add_choice(reminders, reminder_text(appointment.remind),
			appointment.remind, true);
	}
	fRemind = new BMenuField("remind", NULL, reminders);

	fColors = new BColorDots("colors", NULL);
	fColors->SetColors(kColors, kColorCount);
	fColors->SetValue(appointment.color % kColorCount);

	BGridView* const form = new BGridView(px(10), px(8));
	BGridLayout* const grid = form->GridLayout();
	add_row(grid, B_TRANSLATE("Date:"), fDate);
	add_row(grid, B_TRANSLATE("Time:"), fTime);
	grid->AddView(fAllDay, 1, grid->CountRows());
	add_row(grid, B_TRANSLATE("Repeat:"), fRepeat);
	add_row(grid, B_TRANSLATE("Reminder:"), fRemind);
	add_row(grid, B_TRANSLATE("Color:"), fColors);

	BAccentButton* const save = new BAccentButton("save", isNew
			? B_TRANSLATE("Add") : B_TRANSLATE("Save"),
		new BMessage(kMsgOK));
	BLayoutBuilder::Group<> builder(Content()->GroupLayout());
	builder.Add(fText)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(form)
			.AddGlue()
			.End();
	BGroupView* const buttons = new BGroupView(B_HORIZONTAL);
	if (!isNew) {
		buttons->AddChild(new BButton("delete", B_TRANSLATE("Delete"),
			new BMessage(kMsgDelete)));
	}
	BLayoutBuilder::Group<>(buttons->GroupLayout())
		.AddGlue()
		.Add(new BButton("cancel", B_TRANSLATE("Cancel"),
			new BMessage(B_QUIT_REQUESTED)))
		.Add(save);
	builder.Add(buttons);
	SetDefaultButton(save);
	fDate->SetDate(appointment.day.year, appointment.day.month,
		appointment.day.day);
	fTime->SetTime(appointment.hour, appointment.minute, 0);
	fTime->SetEnabled(!appointment.allDay);
	fText->MakeFocus(true);
	Place();
}


void
EditWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOK:
			_Save();
			break;
		case kMsgDelete:
		{
			BMessage remove(kMsgRemove);
			_AddOld(remove);
			Tell(remove);
			PostMessage(B_QUIT_REQUESTED);
			break;
		}
		case kMsgAllDay:
			fTime->SetEnabled(fAllDay->Value() != B_CONTROL_ON);
			fTime->Invalidate();
			break;
		case kMsgChoice:
			// The menu has the mark.
			break;
		default:
			SideWindow::MessageReceived(message);
			break;
	}
}


void
EditWindow::_AddOld(BMessage& message) const
{
	BMessage old;
	add_appointment(old, fAppointment);
	message.AddMessage("old", &old);
}


void
EditWindow::_Save()
{
	BString text(fText->Text());
	text.Trim();
	if (text.IsEmpty()) {
		fText->MakeFocus(true);
		return;
	}
	Appointment changed(fAppointment);
	changed.text = text.String();
	const BDate date = fDate->GetDate();
	const Day day = { date.Year(), date.Month(), date.Day() };
	if (!is_valid(day)) {
		warn(B_TRANSLATE("This date does not exist."));
		return;
	}
	changed.day = day;
	const BTime time = fTime->GetTime();
	changed.hour = time.Hour();
	changed.minute = time.Minute();
	changed.allDay = fAllDay->Value() == B_CONTROL_ON;
	changed.repeat = (repeat_kind)chosen(fRepeat);
	changed.remind = chosen(fRemind);
	changed.color = std::max((int32)0, fColors->Value());

	BMessage saved(kMsgSaved);
	if (!fNew)
		_AddOld(saved);
	BMessage fields;
	add_appointment(fields, changed);
	saved.AddMessage("new", &fields);
	Tell(saved);
	PostMessage(B_QUIT_REQUESTED);
}


// #pragma mark - AllWindow


AllWindow::AllWindow(BWindow* main, const Appointments& appointments)
	:
	SideWindow(main, B_TRANSLATE("All appointments"))
{
	fList = new BSummaryListView("all");
	const Day today = day_of_time(time(NULL));

	// What comes, then what has been, the latest first.
	std::vector<Occurrence> next;
	std::vector<Occurrence> past;
	for (size_t i = 0; i < appointments.size(); i++) {
		Occurrence occurrence = { i, appointments[i].day };
		if (next_day(appointments[i], today, &occurrence.day))
			next.push_back(occurrence);
		else
			past.push_back(occurrence);
	}
	const auto earlier = [&appointments](const Occurrence& one,
			const Occurrence& other) {
		return one.day == other.day
			? is_earlier(appointments[one.index], appointments[other.index])
			: one.day < other.day;
	};
	std::sort(next.begin(), next.end(), earlier);
	std::sort(past.begin(), past.end(), earlier);
	next.insert(next.end(), past.rbegin(), past.rend());

	for (size_t i = 0; i < next.size(); i++) {
		const Appointment& appointment = appointments[next[i].index];
		BString when(long_day_text(next[i].day));
		if (appointment.repeat != kOnce)
			when << ", " << repeat_text(appointment.repeat).ToLower();
		BSummaryListItem* const item = new BSummaryListItem(
			appointment.text.c_str(), when, time_text(appointment));
		item->SetEmphasized(!(next[i].day < today));
		fList->AddItem(item);
		fDays.push_back(next[i].day);
	}
	fList->SetSelectionMessage(new BMessage(kMsgChosen));
	BScrollView* const scroll = new BScrollView("all scroll", fList, 0, false,
		true, B_PLAIN_BORDER);
	scroll->SetExplicitSize(BSize(px(380), px(340)));
	BLayoutBuilder::Group<>(Content()->GroupLayout()).Add(scroll);
	fList->MakeFocus(true);
	Place();
}


void
AllWindow::MessageReceived(BMessage* message)
{
	if (message->what != kMsgChosen) {
		SideWindow::MessageReceived(message);
		return;
	}
	const int32 index = fList->CurrentSelection();
	if (index < 0 || index >= (int32)fDays.size())
		return;
	BMessage show(kMsgSelectDay);
	show.AddInt32("day", day_number(fDays[index]));
	Tell(show);
}
