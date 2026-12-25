/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of A-Book: a month, and one day of it.
 */
#ifndef BOOK_WINDOW_H
#define BOOK_WINDOW_H


#include <Window.h>

#include "ABook.h"


class BStringView;
class DayPanel;
class MonthView;

namespace BAppearanceKit {
	class BChromeView;
	class BToolButton;
}


class BookWindow : public BWindow {
public:
								BookWindow();

	virtual	void				Show();
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_BuildToolBar();
			void				_UpdateIcons();
			void				_Load();
			void				_ShowDay(const Day& day);
			void				_Change(const BMessage& message);
			void				_New();
			void				_SetReminders(bool on);
			void				_UpdateDeskbar();
			void				_ShowMenu();
			void				_ShowSide(BWindow* window);

			Settings			fSettings;
			Appointments		fAppointments;
			Day					fDay;

			BAppearanceKit::BChromeView* fToolBar;
			BAppearanceKit::BToolButton* fNewButton;
			BAppearanceKit::BToolButton* fMoreButton;
			BStringView*		fMonthName;
			MonthView*			fMonth;
			DayPanel*			fPanel;
};


#endif	// BOOK_WINDOW_H
