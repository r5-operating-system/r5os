/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The windows to change an appointment and to see all of them.
 */
#ifndef SIDE_WINDOWS_H
#define SIDE_WINDOWS_H


#include "Calendar.h"
#include "WindowParts.h"


class BCheckBox;
class BMenuField;

namespace BPrivate {
	class DateEdit;
	class TimeEdit;
}

namespace BAppearanceKit {
	class BColorDots;
	class BSummaryListView;
	class BTextField;
}


// Sends kMsgSaved or kMsgRemove to the main window.
class EditWindow : public SideWindow {
public:
								EditWindow(BWindow* main,
									const Appointment& appointment,
									bool isNew);

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Save();
			void				_AddOld(BMessage& message) const;

			Appointment			fAppointment;
			bool				fNew;
			BAppearanceKit::BTextField* fText;
			BPrivate::DateEdit*	fDate;
			BPrivate::TimeEdit*	fTime;
			BCheckBox*			fAllDay;
			BMenuField*			fRepeat;
			BMenuField*			fRemind;
			BAppearanceKit::BColorDots* fColors;
};


// Every appointment, the next one first. A click shows its day.
class AllWindow : public SideWindow {
public:
								AllWindow(BWindow* main,
									const Appointments& appointments);

	virtual	void				MessageReceived(BMessage* message);

private:
			BAppearanceKit::BSummaryListView* fList;
			std::vector<Day>	fDays;
};


#endif	// SIDE_WINDOWS_H
