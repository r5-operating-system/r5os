/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SettingsIndex.h"
#include "SettingsManager.h"
#include "SettingsMessages.h"
#include "SettingsStorage.h"
#include "SettingsWindow.h"

#include <Application.h>
#include <String.h>
#include <StringList.h>

#include <string.h>


class SettingsApp : public BApplication {
public:
								SettingsApp();
	virtual						~SettingsApp();
	virtual	void				ArgvReceived(int32 argc, char** argv);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				ReadyToRun();

private:
			void				_OpenPage(const char* moduleId,
									const BStringList* arguments = NULL);

			SettingsStorage		fStorage;
			SettingsManager		fManager;
			SettingsWindow*		fWindow;
			BString				fPendingPage;
			BStringList			fPendingArguments;
			// "Settings --index": write the page index and quit, without a
			// window (issue #5695)
			bool				fIndexOnly;
			bool				fLoaded;
};


SettingsApp::SettingsApp()
	:
	BApplication("application/x-vnd.R5OS-Settings"),
	fWindow(NULL),
	fIndexOnly(false),
	fLoaded(false)
{
	// Every page is an add-on in add-ons/Settings (ModuleAPI.md);
	// ReadyToRun() loads them.
}


SettingsApp::~SettingsApp()
{
}


/*!	"Settings --page <id>" opens that page, also when Settings already runs
	(the Deskbar network menu opens the Wi-Fi page this way).
*/
void
SettingsApp::ArgvReceived(int32 argc, char** argv)
{
	// "--index" writes the index of the pages (issue #5695). Before the
	// start it is the only thing this team does; a running Settings writes
	// it from the add-ons it has.
	for (int32 i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--index") != 0)
			continue;
		if (fLoaded)
			write_settings_index(&fManager);
		else if (fWindow == NULL && argc == 2)
			fIndexOnly = true;
	}

	// What follows "--page <id>" is for that page (kMsgPageArguments).
	for (int32 i = 1; i + 1 < argc; i++) {
		if (strcmp(argv[i], "--page") != 0)
			continue;
		BStringList arguments;
		for (int32 j = i + 2; j < argc && strcmp(argv[j], "--page") != 0;
				j++) {
			arguments.Add(argv[j]);
		}
		_OpenPage(argv[i + 1], &arguments);
	}
}


void
SettingsApp::MessageReceived(BMessage* message)
{
	if (message->what == kMsgOpenPage) {
		const char* moduleId;
		if (message->FindString("module", &moduleId) == B_OK) {
			_OpenPage(moduleId);
			return;
		}
	}
	// Tracker forwards a colour dropped on the desktop, as it does to
	// Backgrounds, so the Wallpaper page does not write its old colour back.
	const void* data = NULL;
	ssize_t size = 0;
	if (message->FindData("RGBColor", B_RGB_COLOR_TYPE, &data, &size) == B_OK
		&& size >= (ssize_t)sizeof(rgb_color)) {
		if (fWindow != NULL) {
			BMessage changed(kMsgDesktopColorChanged);
			changed.AddData("RGBColor", B_RGB_COLOR_TYPE, data, size);
			fWindow->PostMessage(&changed);
		}
		return;
	}
	BApplication::MessageReceived(message);
}


void
SettingsApp::ReadyToRun()
{
	if (fIndexOnly) {
		fManager.LoadAddOns(NULL);
		fLoaded = true;
		write_settings_index(&fManager);
		Quit();
		return;
	}
	fWindow = new SettingsWindow(&fManager, &fStorage);
	fManager.LoadAddOns(fWindow->Context());
	fLoaded = true;
	write_settings_index(&fManager);
	fWindow->ModulesLoaded();
	fWindow->Show();
	if (fPendingPage.Length() > 0) {
		BStringList arguments(fPendingArguments);
		_OpenPage(fPendingPage.String(), &arguments);
		fPendingPage = "";
		fPendingArguments.MakeEmpty();
	}
}


void
SettingsApp::_OpenPage(const char* moduleId, const BStringList* arguments)
{
	if (fWindow == NULL) {
		fPendingPage = moduleId;
		if (arguments != NULL)
			fPendingArguments = *arguments;
		return;
	}
	BMessage message(kMsgOpenPage);
	message.AddString("module", moduleId);
	if (arguments != NULL && !arguments->IsEmpty())
		message.AddStrings("args", *arguments);
	fWindow->PostMessage(&message);
	fWindow->Activate();
}


int
main()
{
	SettingsApp app;
	app.Run();
	return 0;
}
