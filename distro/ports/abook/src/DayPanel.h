/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One day: the date, and a card for each appointment.
 */
#ifndef DAY_PANEL_H
#define DAY_PANEL_H


#include <GroupView.h>

#include "Calendar.h"


class BGroupView;
class BStringView;


// A click on a card sends kMsgEditOne to the window.
class DayPanel : public BGroupView {
public:
								DayPanel();

			void				ShowDay(const Day& day,
									const Appointments& appointments);

private:
			BStringView*		fNumber;
			BStringView*		fName;
			BGroupView*			fSheet;
};


#endif	// DAY_PANEL_H
