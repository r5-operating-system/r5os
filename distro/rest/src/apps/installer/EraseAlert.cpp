/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "EraseAlert.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <GroupView.h>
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
	BMessage* message, const char* iconName)
	:
	BWindow(BRect(0, 0, install_px(440) - 1, install_px(200)), title,
		B_MODAL_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_CLOSABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fMessage(message),
	fConsent(NULL)
{
	if (parent != NULL) {
		AddToSubset(parent);
		// Made in the parent's thread, so its window is locked here.
		if (InstallPanelView* panel = dynamic_cast<InstallPanelView*>(
				parent->FindView("panel"))) {
			fPanel = BMessenger(panel);
		}
	}

	// The icon is Haiku's error icon (owner, 7 Dec 2026), 40 pixels;
	// "Try R5 without installing?" passes "dialog-information".
	BBitmap* icon = install_system_icon(iconName, install_px(40));
	BIconView* iconView = new BIconView("icon", icon);
	delete icon;

	BStringView* titleView = new InstallLabel("title", title, 14.5f, true,
		255);

	// The text wraps inside the 440 pixel alert: 22 + 40 + 16 + text + 22.
	float textWidth = install_px(440 - 22 - 40 - 16 - 22);
	InstallText* textView = new InstallText("text", text, 12.5f, false, 219);
	textView->SetExplicitMinSize(BSize(textWidth, B_SIZE_UNSET));
	textView->SetExplicitMaxSize(BSize(textWidth, B_SIZE_UNSET));

	// A BCheckBox label does not wrap, so the box has no label and the
	// sentence beside it wraps inside the alert (n4a). A click on the
	// sentence ticks the box, as a click on a label does; Space on the
	// focused box works as before.
	BGroupView* consentRow = NULL;
	if (consent != NULL) {
		fConsent = new BCheckBox("consent", NULL,
			new BMessage(kMsgConsent));
		BFont consentFont = install_font(12.5f, true);
		fConsent->SetFont(&consentFont);
		InstallText* consentText = new InstallText("consentText", consent,
			12.5f, true, 255);
		consentText->SetToggle(fConsent);
		float boxWidth = fConsent->PreferredSize().width;
		consentText->SetExplicitMinSize(BSize(textWidth - boxWidth
			- install_px(4), B_SIZE_UNSET));
		consentText->SetExplicitMaxSize(BSize(textWidth - boxWidth
			- install_px(4), B_SIZE_UNSET));

		consentRow = new BGroupView(B_VERTICAL, 0);
		BLayoutBuilder::Group<>(consentRow)
			.AddStrut(install_px(16) - install_px(4))
			.AddGroup(B_HORIZONTAL, install_px(4))
				.AddGroup(B_VERTICAL, 0)
					.Add(fConsent)
					.AddGlue()
				.End()
				.Add(consentText)
			.End();
	}

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	fErase = new BAccentButton("erase", eraseLabel, new BMessage(kMsgErase));
	fErase->SetDestructive(fConsent != NULL);
	fErase->SetEnabled(fConsent == NULL);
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
			.Add(consentRow != NULL ? (BView*)consentRow
				: (BView*)new BGroupView(B_VERTICAL, 0))
			.AddStrut(install_px(16))
			.AddGroup(B_HORIZONTAL, install_px(10))
				.AddGlue()
				.Add(cancel)
				.Add(fErase)
			.End()
		.End();

	cancel->MakeDefault(true);
	// The height comes from the layout, as BAlert::_Prepare() does: the
	// wrapped text and the consent sentence make it (height for width).
	// The fixed height of the window rect cut the buttons off.
	ResizeToPreferred();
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
EraseAlert::Show()
{
	_DimParent(true);
	BWindow::Show();
}


void
EraseAlert::Quit()
{
	_DimParent(false);
	BWindow::Quit();
}


void
EraseAlert::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgConsent:
			if (fConsent != NULL)
				fErase->SetEnabled(fConsent->Value() == B_CONTROL_ON);
			break;
		case kMsgErase:
			if (fConsent != NULL && fConsent->Value() != B_CONTROL_ON)
				break;
			if (fMessage != NULL)
				fTarget.SendMessage(fMessage);
			Quit();
			break;
		default:
			BWindow::MessageReceived(message);
	}
}


void
EraseAlert::_DimParent(bool dimmed)
{
	// A message, not a lock: Quit() runs in the alert's own thread.
	if (!fPanel.IsValid())
		return;
	BMessage message(kMsgInstallPanelDim);
	message.AddBool("dimmed", dimmed);
	fPanel.SendMessage(&message);
}
