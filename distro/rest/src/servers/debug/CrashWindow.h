/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef CRASH_WINDOW_H
#define CRASH_WINDOW_H


#include <String.h>
#include <Window.h>


enum {
	kActionKillTeam,
	kActionDebugTeam,
	kActionWriteCoreFile,
	kActionSaveReportTeam,
	kActionPromptUser,
	kActionShowReport,
	kActionOpenAgain
};


struct crash_info {
	BString	name;
	BString	path;
	bool	saves;			// a report is saved without asking
	bool	canReport;
	bool	canOpenAgain;
};


// What a person sees when a program stops (docs/design/
// problem-reports-mockup/crash.png).
class CrashWindow : public BWindow {
public:
								CrashWindow(const crash_info& info);

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

			// Shows the window and waits for the person's choice. The window
			// is gone afterwards, as with BAlert.
			int32				Go();

private:
			int32				fAction;
			int32*				fAnswer;
			sem_id				fAnswered;
};


#endif	// CRASH_WINDOW_H
