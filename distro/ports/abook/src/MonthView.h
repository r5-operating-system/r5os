/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A month, with what is planned in it.
 */
#ifndef MONTH_VIEW_H
#define MONTH_VIEW_H


#include <View.h>

#include "Calendar.h"


// Sends kMsgSelectDay to its window when a day is chosen, and kMsgNew for a
// double click or Enter.
class MonthView : public BView {
public:
								MonthView();

			// The view keeps the pointer.
			void				SetAppointments(
									const Appointments* appointments);
			// Shows the month of this day.
			void				SetDay(const Day& day);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragged);
	virtual	void				KeyDown(const char* bytes, int32 count);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Pulse();

private:
			float				_HeaderHeight() const;
			BRect				_Cell(int32 index) const;
			int32				_CellAt(BPoint where) const;
			void				_DrawCell(int32 index);
			void				_Choose(const Day& day);

			const Appointments*	fAppointments;
			Day					fDay;
			Day					fToday;
			int32				fFirst;
				// the day_number() of the first cell
			int32				fRows;
			int32				fHover;
};


#endif	// MONTH_VIEW_H
