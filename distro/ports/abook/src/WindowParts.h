/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Small things for the windows of A-Book.
 */
#ifndef WINDOW_PARTS_H
#define WINDOW_PARTS_H


#include <InterfaceDefs.h>
#include <Messenger.h>
#include <String.h>
#include <Window.h>

#include "Calendar.h"


namespace BAppearanceKit {
	class BChromeView;
}


static const int32 kColorCount = 5;
extern const rgb_color kColors[kColorCount];

float		px(float value);
	// a size at font size 12, for the size of the plain font

void		warn(const char* text, status_t status = B_OK);

rgb_color	quiet(color_which background, color_which text);

// A day in the words of the locale; the format is that of BDateFormat.
BString		day_text(const Day& day, const char* format);
// "Friday, 25 December 2026" the way the locale has it.
BString		long_day_text(const Day& day);
BString		time_text(const Appointment& appointment);
BString		repeat_text(repeat_kind repeat);
BString		reminder_text(int32 minutes);


// Sits in front of the main window, on glass.
class SideWindow : public BWindow {
public:
								SideWindow(BWindow* main, const char* title);

	virtual	void				Show();

protected:
			BAppearanceKit::BChromeView* Content() const
									{ return fContent; }
			void				Tell(BMessage& message);
			void				Place();
				// when the window is laid out

private:
			BAppearanceKit::BChromeView* fContent;
			BMessenger			fMain;
			BRect				fMainFrame;
};


#endif	// WINDOW_PARTS_H
