/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "EraseAlert.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextView.h>

#include <AccentButton.h>
#include <R5IconView.h>

#include "InstallViews.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerWindow"


using namespace BAppearanceKit;


static const uint32 kMsgConsent = 'r5EC';
static const uint32 kMsgErase = 'r5EE';


EraseAlert::EraseAlert(BWindow* parent, const char* title, const char* text,
	const char* consent, const char* eraseLabel, BMessenger target,
	BMessage* message)
	:
	BWindow(BRect(0, 0, install_px(440) - 1, install_px(200)), title,
		B_MODAL_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_CLOSABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fMessage(message)
{
	if (parent != NULL)
		AddToSubset(parent);

	// The icon is Haiku's error icon (owner, 7 Dec 2026), 40 pixels.
	BBitmap* icon = install_system_icon("dialog-error", install_px(40));
	BIconView* iconView = new BIconView("icon", icon);
	delete icon;

	BStringView* titleView = new BStringView("title", title);
	BFont titleFont = install_font(14.5f, true);
	titleView->SetFont(&titleFont);

	// The text wraps inside the 440 pixel alert: 22 + 40 + 16 + text + 22.
	float textWidth = install_px(440 - 22 - 40 - 16 - 22);
	BTextView* textView = new BTextView("text");
	textView->MakeEditable(false);
	textView->MakeSelectable(false);
	textView->SetWordWrap(true);
	textView->SetStylable(false);
	BFont textFont = install_font(12.5f, false);
	rgb_color textColor = mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 219);
	textView->SetFontAndColor(&textFont, B_FONT_ALL, &textColor);
	textView->SetText(text);
	textView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	textView->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	textView->SetInsets(0, 0, 0, 0);
	textView->SetExplicitMinSize(BSize(textWidth, B_SIZE_UNSET));
	textView->SetExplicitMaxSize(BSize(textWidth, B_SIZE_UNSET));

	fConsent = new BCheckBox("consent", consent, new BMessage(kMsgConsent));
	BFont consentFont = install_font(12.5f, true);
	fConsent->SetFont(&consentFont);

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	fErase = new BAccentButton("erase", eraseLabel, new BMessage(kMsgErase));
	fErase->SetDestructive(true);
	fErase->SetEnabled(false);
	BFont buttonFont = install_font(13, false);
	cancel->SetFont(&buttonFont);
	cancel->SetExplicitMinSize(BSize(B_SIZE_UNSET, install_px(32)));
	cancel->SetExplicitMaxSize(BSize(B_SIZE_UNSET, install_px(32)));
	fErase->SetExplicitMinSize(BSize(B_SIZE_UNSET, install_px(32)));
	fErase->SetExplicitMaxSize(BSize(B_SIZE_UNSET, install_px(32)));

	BLayoutBuilder::Group<>(this, B_HORIZONTAL, install_px(16))
		.SetInsets(install_px(22), install_px(20), install_px(22),
			install_px(18))
		.AddGroup(B_VERTICAL, 0)
			.Add(iconView)
			.AddGlue()
		.End()
		.AddGroup(B_VERTICAL, 0)
			.Add(titleView)
			.AddStrut(install_px(6))
			.Add(textView)
			.AddStrut(install_px(16) - install_px(4))
			.Add(fConsent)
			.AddStrut(install_px(16))
			.AddGroup(B_HORIZONTAL, install_px(10))
				.AddGlue()
				.Add(cancel)
				.Add(fErase)
			.End()
		.End();

	cancel->MakeDefault(true);
	if (parent != NULL)
		CenterIn(parent->Frame());
	else
		CenterOnScreen();
}


EraseAlert::~EraseAlert()
{
	delete fMessage;
}


void
EraseAlert::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgConsent:
			fErase->SetEnabled(fConsent->Value() == B_CONTROL_ON);
			break;
		case kMsgErase:
			if (fConsent->Value() != B_CONTROL_ON)
				break;
			if (fMessage != NULL)
				fTarget.SendMessage(fMessage);
			Quit();
			break;
		default:
			BWindow::MessageReceived(message);
	}
}
