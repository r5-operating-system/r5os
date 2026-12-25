/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The administrator prompt (2 Dec 2026): Sign in asks the person at the
 * screen whether a program may change the computer, on Login's own screen
 * over a dimmed picture of the desktop (BAdminKit::BAdminRequest).
 */
#ifndef R5_ELEVATION_WINDOW_H
#define R5_ELEVATION_WINDOW_H


#include <String.h>
#include <Window.h>


class BBitmap;
class BButton;
class BGroupLayout;
class BListView;
class BStringView;
class BView;

namespace BAppearanceKit {
	class BPasswordControl;
}


// Login's own messages (r5_admin_mark_local()).
// Show the next question in the queue.
const uint32 kElevationShow = 'elsh';
// The answer: int32 "ticket", bool "allowed", and for a standard account
// string "name" and "password".
const uint32 kElevationAnswer = 'elan';
// Once a second: the two minutes, programs that quit, grants of programs
// that quit.
const uint32 kElevationTick = 'eltk';


class ElevationWindow : public BWindow {
public:
	// "info": int32 "ticket", string "program", "path", "reason",
	// "package", "publisher", bool "verified", bool "administrator" (the
	// person who asks), and the administrators to choose from in the
	// repeated strings "admin login" and "admin name". "screen" is the
	// picture of the desktop, small and already dimmed, which is stretched
	// over the screen (the window takes it), or NULL.
								ElevationWindow(const BMessage& info,
									BBitmap* screen);
	virtual						~ElevationWindow();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				ScreenChanged(BRect frame, color_space mode);
	virtual	void				Show();

			int32				Ticket() const { return fTicket; }

private:
			void				_Answer(bool allowed);
			void				_ToggleDetails();
			void				_FitToContent();
			void				_Pick(const char* login);
			void				_SetFeedback(const char* text, bool error);
			void				_ApplyColors();
			void				_RenewIcons();

			BWindow*			fCover;
			int32				fTicket;
			bool				fNeedsPassword;
			bool				fVerified;
			BString				fPicked;
			BGroupLayout*		fMainLayout;
			BView*				fDetails;
			bool				fDetailsShown;
			BButton*			fDetailsButton;
			BView*				fCards;
			BListView*			fList;
			BAppearanceKit::BPasswordControl* fPassword;
			BStringView*		fFeedback;
			bool				fFeedbackIsError;
			BButton*			fYes;
			BButton*			fNo;
			BBitmap*			fCardAvatar;
			BBitmap*			fListAvatar;
			BString				fProgramPath;
};


#endif	// R5_ELEVATION_WINDOW_H
