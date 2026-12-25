/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef BESHARE_SETTINGS_WINDOW_H
#define BESHARE_SETTINGS_WINDOW_H

#include <app/Message.h>
#include <app/Messenger.h>
#include <SettingsWindow.h>

#include "BeShareNameSpace.h"
#include "ShareConstants.h"

class BCheckBox;
class BMenuField;

namespace beshare {

/* The settings of BeShare.  This window has a copy of the values, under the
 * names that they have in the settings file, and tells the main window about
 * every change with that window's own commands.
 */
class BeShareSettingsWindow : public BAppearanceKit::BSettingsWindow {
public:
	enum {
		// a new copy of the values, for when a chat command changed one
		SETTINGSWINDOW_COMMAND_SHOW_VALUES = '$set',
		SETTINGSWINDOW_COMMAND_ACTIVATE
	};

	BeShareSettingsWindow(const BMessenger& mainWindow, const BMessage& values);

	virtual void MessageReceived(BMessage* msg);
	virtual void Revert();
	virtual void Defaults();

	/* What the others see as the speed of our connection */
	static const char* GetBandwidthLabel(int32 bps);

	/* True if messages of kind (filter) are shown in, or written to, (destination) to begin with */
	static bool GetDefaultFilter(int destination, int filter);

private:
	enum {NUM_NUMBERS = 9, NUM_SWITCHES = 9};

	BView* GeneralPage();
	BView* TransfersPage();
	BView* MessagesPage();

	BMenuField* MakeNumberField(const char* key, int label);
	BCheckBox* MakeSwitch(const char* key, int label);
	void AddChoice(const char* key, const char* label, int32 value);
	void AddLimits(const char* key);

	void ShowValues();
	void Apply(const BMessage& newValues);  // shows and sends what is different

	BMessenger fMainWindow;
	BMessage fValues;
	BMessage fOriginal;

	BMenuField* fNumberFields[NUM_NUMBERS];
	BCheckBox* fSwitches[NUM_SWITCHES];
	BCheckBox* fFilters[NUM_DESTINATIONS][NUM_FILTERS];
};

} // namespace beshare

#endif
