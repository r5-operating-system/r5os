/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A-Book for R5.
 */


#include <Application.h>
#include <Catalog.h>
#include <Notification.h>

#include <AboutPanel.h>

#include <string.h>

#include "ABook.h"
#include "BookWindow.h"
#include "WindowParts.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "BookApp"


static const bigtime_t kNotificationTime = 60000000;
	// longer than others: somebody can be away for a moment


class BookApp : public BApplication {
public:
								BookApp();

	virtual	void				ArgvReceived(int32 count, char** arguments);
	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AboutRequested();

private:
			void				_ShowWindow();
			void				_Remind();

			BookWindow*			fWindow;
				// the program ends when it closes
			bool				fOnlyReminders;
};


BookApp::BookApp()
	:
	BApplication(kSignature),
	fWindow(NULL),
	fOnlyReminders(false)
{
}


void
BookApp::_ShowWindow()
{
	if (fWindow == NULL) {
		fWindow = new BookWindow;
		fWindow->Show();
	} else if (fWindow->Lock()) {
		if (fWindow->IsMinimized())
			fWindow->Minimize(false);
		fWindow->Activate();
		fWindow->Unlock();
	}
}


void
BookApp::ArgvReceived(int32 count, char** arguments)
{
	if (count > 1 && strcmp(arguments[1], kRemindArgument) == 0) {
		fOnlyReminders = fWindow == NULL;
		_Remind();
	}
}


void
BookApp::ReadyToRun()
{
	if (fOnlyReminders) {
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	_ShowWindow();
}


void
BookApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_SILENT_RELAUNCH:
			_ShowWindow();
			break;
		case kMsgRemindersOff:
			if (fWindow != NULL)
				fWindow->PostMessage(kMsgRemindersOff);
			break;
		case kMsgAbout:
			AboutRequested();
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


/*!	The item in the Deskbar starts A-Book for this, so that a notification
	comes from A-Book, and a click on it opens the window.
*/
void
BookApp::_Remind()
{
	Appointments appointments;
	if (load_appointments(&appointments) != B_OK)
		return;
	const time_t now = time(NULL);
	const Day today = day_of_time(now);
	const std::vector<Occurrence> due = due_reminders(appointments,
		last_reminded(), now);
	for (size_t i = 0; i < due.size(); i++) {
		const Appointment& appointment = appointments[due[i].index];
		const int32 days = day_number(due[i].day) - day_number(today);
		BString when = days == 0 ? BString(B_TRANSLATE("Today"))
			: days == 1 ? BString(B_TRANSLATE("Tomorrow"))
			: long_day_text(due[i].day);
		when << ", " << time_text(appointment);
		BNotification notification(B_IMPORTANT_NOTIFICATION);
		notification.SetGroup("A-Book");
		notification.SetTitle(appointment.text.c_str());
		notification.SetContent(when);
		notification.SetOnClickApp(kSignature);
		if (notification.Send(kNotificationTime) != B_OK) {
			// The next minute tries again.
			return;
		}
	}
	set_last_reminded(now);
}


void
BookApp::AboutRequested()
{
	BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
		"A-Book", kSignature);
	about->SetVersionNote(B_TRANSLATE("Enhanced for R5 Operating System"),
		ABOOK_VERSION);
	about->SetDescription(B_TRANSLATE("A calendar that tells you in time "
		"what is coming."));
	about->AddInfo("A-Book", "Maurice Michalski");
	about->AddInfo(B_TRANSLATE("The version for R5"),
		"R5 Operating System Contributors");
	about->AddInfo(B_TRANSLATE("License"), "MIT");
	about->Show();
}


int
main()
{
	BookApp app;
	app.Run();
	return 0;
}
