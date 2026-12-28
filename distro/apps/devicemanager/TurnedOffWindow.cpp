/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Device Manager. Distributed under the terms of the MIT License.
 */


#include "TurnedOffWindow.h"

#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Path.h>
#include <ScrollView.h>
#include <StringView.h>

#include "DriverControl.h"
#include "Messages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TurnedOffWindow"


TurnedOffWindow::TurnedOffWindow(BMessenger mainWindow)
	:
	BWindow(BRect(0, 0, 459, 299), B_TRANSLATE("Turned-off drivers"),
		B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fMainWindow(mainWindow)
{
	fList = new BListView("drivers", B_SINGLE_SELECTION_LIST);
	fList->SetSelectionMessage(new BMessage(kMsgSelectionChanged));
	fList->SetInvocationMessage(new BMessage(kMsgTurnOnSelected));
	BScrollView* scroll = new BScrollView("drivers-scroll", fList, 0, false,
		true);
	fTurnOnButton = new BButton("turn-on", B_TRANSLATE("Turn on"),
		new BMessage(kMsgTurnOnSelected));
	BStringView* note = new BStringView("note",
		B_TRANSLATE("A driver you turn on loads after a restart."));
	note->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	float unit = be_plain_font->Size() / 12.0f;
	scroll->SetExplicitMinSize(BSize(floorf(330 * unit), floorf(110 * unit)));
	BButton* close = new BButton("close", B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(note)
		.Add(scroll, 1.0f)
		.AddGroup(B_HORIZONTAL)
			.Add(fTurnOnButton)
			.AddGlue()
			.Add(close)
		.End();

	UpdateSizeLimits();
	ResizeTo(floorf(459 * unit), floorf(299 * unit));
	CenterOnScreen();
	_Refresh();
	fList->MakeFocus(true);
}


void
TurnedOffWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSelectionChanged:
		{
			int32 index = fList->CurrentSelection();
			fTurnOnButton->SetEnabled(index >= 0
				&& index < (int32)fDrivers.size());
			break;
		}

		case kMsgTurnOnSelected:
		{
			int32 index = fList->CurrentSelection();
			if (index < 0 || index >= (int32)fDrivers.size())
				break;
			BMessage turnOn(kMsgTurnOnPath);
			turnOn.AddString("path", fDrivers[index].path);
			fMainWindow.SendMessage(&turnOn);
			break;
		}

		case kMsgTurnedOffRefresh:
			_Refresh();
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
TurnedOffWindow::_Refresh()
{
	BString selected;
	int32 index = fList->CurrentSelection();
	if (index >= 0 && index < (int32)fDrivers.size())
		selected = fDrivers[index].path;
	while (BListItem* item = fList->RemoveItem((int32)0))
		delete item;

	fDrivers.clear();
	dm_turned_off_drivers(fDrivers);
	fTurnOnButton->SetEnabled(false);
	for (size_t i = 0; i < fDrivers.size(); i++) {
		BPath path(fDrivers[i].path.String());
		BString label;
		label << path.Leaf() << "  \xE2\x80\x94  ";
		if (dm_is_system_driver(fDrivers[i].path))
			label << fDrivers[i].package;
		else {
			BString package(B_TRANSLATE("%package% (your packages)"));
			package.ReplaceFirst("%package%", fDrivers[i].package);
			label << package;
		}
		fList->AddItem(new BStringItem(label));
		if (fDrivers[i].path == selected)
			fList->Select(i);
	}
	if (fDrivers.empty()) {
		BStringItem* none = new BStringItem(
			B_TRANSLATE("No drivers are turned off."));
		none->SetEnabled(false);
		fList->AddItem(none);
	}
}
