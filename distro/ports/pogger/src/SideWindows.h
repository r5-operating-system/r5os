/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The windows to add a feed, to change it, and with the settings.
 */
#ifndef SIDE_WINDOWS_H
#define SIDE_WINDOWS_H


#include "Pogger.h"
#include "Store.h"
#include "WindowParts.h"


class BButton;
class BCheckBox;
class BFilePanel;
class BMenuField;
class BStringView;

namespace BAppearanceKit {
	class BTextField;
}


// To the main window
enum {
	kMsgFeedAdded = 'pgfa',
		// "name": string
	kMsgFeedChanged = 'pgfc',
		// "ref": entry_ref, "name" and "address": string
	kMsgSettingsChanged = 'pgsc'
};


class AddFeedWindow : public SideWindow {
public:
								AddFeedWindow(BWindow* main,
									const char* address);
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Add();
			void				_Finish(const char* text);

			BAppearanceKit::BTextField* fAddress;
			BStringView*		fStatus;
			BButton*			fAdd;
			UpdaterCall			fCall;
};


class EditFeedWindow : public SideWindow {
public:
								EditFeedWindow(BWindow* main,
									const Subscription& subscription);
	virtual	void				MessageReceived(BMessage* message);

private:
			entry_ref			fRef;
			BAppearanceKit::BTextField* fName;
			BAppearanceKit::BTextField* fAddress;
};


class SettingsWindow : public SideWindow {
public:
								SettingsWindow(BWindow* main);
	virtual						~SettingsWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Show();
			void				_Save();

			Settings			fSettings;
			BMenuField*			fInterval;
			BCheckBox*			fNotifyNew;
			BCheckBox*			fNotifyFailure;
			BStringView*		fFolder;
			BFilePanel*			fPanel;
};


// What somebody typed as an address: "haiku-os.org" is https, and "feed:" is
// what a web browser gives.
BString		web_address(const char* typed);


#endif	// SIDE_WINDOWS_H
