/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Small things for the windows of Pogger.
 */
#ifndef WINDOW_PARTS_H
#define WINDOW_PARTS_H


#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <Window.h>


class BMessageRunner;

namespace BAppearanceKit {
	class BChromeView;
}


float		px(float value);
	// a size at font size 12, for the size of the plain font

void		warn(const char* text);

// Today the time, yesterday that word, before that the day.
BString		when_text(time_t when);
// The same in a sentence: the day and the time.
BString		long_when_text(time_t when);

status_t	open_web_page(const char* address);


// A message to the updater, which starts when it does not run. The answers go
// to a window. That also hears it when the updater stopped without one.
class UpdaterCall {
public:
								UpdaterCall(BWindow* window);
								~UpdaterCall();

			status_t			Start(BMessage& message);
			void				Finished();
			bool				IsBusy() const { return fRunner != NULL; }
			// For kMsgCheckUpdater: true when no answer will come.
			bool				IsGone() const;

private:
			BWindow*			fWindow;
			BMessageRunner*		fRunner;
};

enum {
	kMsgCheckUpdater = 'pgcu'
};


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
