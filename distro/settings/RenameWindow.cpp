/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * The computer, on one page. Rename uses the hostname file the
 * system already reads.
 */


#include "RenameWindow.h"

#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>

#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Rename"


static const uint32 kMsgSubmit = 'rnSb';


bool
rename_host_name_ok(const char* name)
{
	if (name == NULL || name[0] == '\0')
		return false;
	size_t length = strlen(name);
	if (length > 63 || name[0] == '-' || name[length - 1] == '-')
		return false;
	for (size_t i = 0; i < length; i++) {
		char c = name[i];
		bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
		bool digit = c >= '0' && c <= '9';
		if (!letter && !digit && c != '-')
			return false;
	}
	return true;
}


RenameWindow::RenameWindow(const char* name, const BMessenger& target,
	uint32 what, rename_check check, const char* rule)
	:
	BWindow(BRect(0, 0, 360, 120), B_TRANSLATE("Rename"), B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fName(NULL),
	fError(NULL),
	fTarget(target),
	fWhat(what),
	fCheck(check),
	fRule(rule),
	fOldName(name)
{
	fName = new BTextControl("name", B_TRANSLATE("Name:"), name, NULL);
	fError = new BStringView("error", "");
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BButton* rename = new BButton("rename", B_TRANSLATE("Rename"),
		new BMessage(kMsgSubmit));
	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fName)
		.Add(fError)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.AddGlue()
			.Add(cancel)
			.Add(rename)
			.End();
	fName->SetTarget(this);
	rename->SetTarget(this);
	cancel->SetTarget(this);
	SetDefaultButton(rename);
	fName->MakeFocus(true);
	CenterOnScreen();
}


void
RenameWindow::MessageReceived(BMessage* message)
{
	if (message->what == kMsgSubmit) {
		_Submit();
		return;
	}
	BWindow::MessageReceived(message);
}


void
RenameWindow::_Submit()
{
	const char* name = fName->Text();
	bool good = fCheck != NULL ? fCheck(name) : name[0] != '\0';
	if (!good) {
		fError->SetText(fRule.String());
		return;
	}
	if (fOldName != name) {
		BMessage apply(fWhat);
		apply.AddString("name", name);
		apply.AddString("old name", fOldName);
		fTarget.SendMessage(&apply);
	}
	PostMessage(B_QUIT_REQUESTED);
}
