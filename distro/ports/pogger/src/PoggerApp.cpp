/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Pogger for R5.
 */


#include <Application.h>
#include <Catalog.h>
#include <Entry.h>
#include <Messenger.h>

#include <AboutPanel.h>

#include <vector>

#include "DeskbarItem.h"
#include "FeedParser.h"
#include "Pogger.h"
#include "PoggerWindow.h"
#include "SideWindows.h"
#include "Store.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PoggerApp"


class PoggerApp : public BApplication {
public:
								PoggerApp();

	virtual	void				ArgvReceived(int32 count, char** arguments);
	virtual	void				RefsReceived(BMessage* message);
	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AboutRequested();

private:
			void				_ShowWindow();

			PoggerWindow*		fWindow;
				// the program ends when it closes
};


PoggerApp::PoggerApp()
	:
	BApplication(kSignature),
	fWindow(NULL)
{
	register_types();
}


void
PoggerApp::_ShowWindow()
{
	if (fWindow == NULL) {
		fWindow = new PoggerWindow;
		fWindow->Show();
	} else if (fWindow->Lock()) {
		if (fWindow->IsMinimized())
			fWindow->Minimize(false);
		fWindow->Activate();
		fWindow->Unlock();
	}
}


void
PoggerApp::ArgvReceived(int32 count, char** arguments)
{
	BMessage refs(B_REFS_RECEIVED);
	for (int32 i = 1; i < count; i++) {
		entry_ref ref;
		if (get_ref_for_path(arguments[i], &ref) == B_OK
			&& BEntry(&ref).Exists()) {
			refs.AddRef("refs", &ref);
			continue;
		}
		// what a web browser gives for a "feed:" link
		const BString address = web_address(arguments[i]);
		if (!is_web_address(address.String()))
			continue;
		_ShowWindow();
		BMessage add(kMsgAddFeed);
		add.AddString("address", address);
		fWindow->PostMessage(&add);
	}
	if (refs.HasRef("refs"))
		RefsReceived(&refs);
}


void
PoggerApp::RefsReceived(BMessage* message)
{
	_ShowWindow();
	fWindow->PostMessage(message);
}


void
PoggerApp::ReadyToRun()
{
	_ShowWindow();
	// Somebody can have come from another computer with their feeds.
	Settings settings;
	settings.Load();
	std::vector<Subscription> feeds;
	load_subscriptions(feeds);
	if (settings.interval != 0 && !feeds.empty())
		show_in_deskbar(true);
}


void
PoggerApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgShowWindow:
		case B_SILENT_RELAUNCH:
			_ShowWindow();
			break;
		case kMsgSettings:
			_ShowWindow();
			fWindow->PostMessage(kMsgSettings);
			break;
		case kMsgAbout:
			AboutRequested();
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


void
PoggerApp::AboutRequested()
{
	BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
		"Pogger", kSignature);
	about->SetVersionNote(B_TRANSLATE("Enhanced for R5 Operating System"),
		POGGER_VERSION);
	about->SetDescription(B_TRANSLATE("Read the news of websites that have "
		"a feed."));
	about->AddInfo("Pogger", "Jaidyn Levesque");
	about->AddInfo(B_TRANSLATE("The version for R5"),
		"R5 Operating System Contributors");
	about->AddInfo(B_TRANSLATE("License"), "MIT");
	about->Show();
}


int
main()
{
	PoggerApp app;
	app.Run();
	return 0;
}
