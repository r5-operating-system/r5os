/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>
 * Copyright 2010-2021, Adrien Destugues, pulkomandy@pulkomandy.tk.
 * Copyright 2011, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2020-2021, Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "BootPromptWindow.h"

#include <new>
#include <stdio.h>

#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <IconUtils.h>
#include <LayoutBuilder.h>
#include <Locale.h>
#include <Roster.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <LocaleRoster.h>
#include <Resources.h>
#include <AccentButton.h>
#include <ChoiceCard.h>
#include <WindowEffects.h>
#include <R5Admin.h>
// SPDX-SnippetEnd

#include "BootPrompt.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "InstallViews.h"
// The language choice, shared with the installer's pill.
#include "LanguageKeymap.h"
// kDeskbarSignature, as the rest of the system has it.
#include "tracker_private.h"
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "BootPromptWindow"


namespace BPrivate {
	void ForceUnloadCatalog();
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
using BAppearanceKit::BAccentButton;
using BAppearanceKit::BChoiceCard;


// The welcome screen of docs/design/INSTALLER.md, section 1a, mockup "w1":
// the installer's panel and header, two choice cards and Next. Full screen
// on the installation media, a window with a tab elsewhere, as the
// installer. Sizes are the mockup's pixels at a 12 point font.
static const float kCardHeight = 250;
static const float kCardIcon = 96;
// SPDX-SnippetEnd


// #pragma mark -


BootPromptWindow::BootPromptWindow()
	:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The installer's tab, title and flags, so the panel does not jump at
	// the hand-over (install_window_flags(), install_place_panel()).
	BWindow(BRect(0, 0, install_px(800) - 1, install_px(580) - 1),
		kInstallPanelTitle, B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
		install_window_flags(B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_NOT_MINIMIZABLE | B_ASYNCHRONOUS_CONTROLS
			| B_QUIT_ON_WINDOW_CLOSE),
		B_ALL_WORKSPACES),
	fHeader(new InstallHeader()),
	fTryCard(new BChoiceCard("try", "")),
	fInstallCard(new BChoiceCard("install", "")),
	fHint(new InstallLabel("hint", "", 12, false, 160)),
	fNextButton(new BAccentButton("next", "",
		new BMessage(MSG_WELCOME_NEXT)))
{
	// W2, W8, W9: a marker, a real Haiku icon and a title, nothing under
	// it. Try R5 is the plain hard disk of Haiku's disk drivers, Install
	// R5 the Installer's own icon (BootPrompt.rdef).
	BChoiceCard* cards[] = { fTryCard, fInstallCard };
	const char* icons[] = { "Drive", "Installer" };
	for (int32 i = 0; i < 2; i++) {
		cards[i]->SetShowsMarker(true);
		cards[i]->SetIconAbove(true);
		BBitmap* icon = _CardIcon(icons[i]);
		if (icon != NULL)
			cards[i]->SetIcon(icon);
		delete icon;
		cards[i]->SetExplicitMinSize(BSize(B_SIZE_UNSET,
			install_px(kCardHeight)));
		cards[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
			install_px(kCardHeight)));
	}
	// W6: Try R5 is chosen in advance, so Enter alone never starts the
	// installer.
	fTryCard->SetValue(B_CONTROL_ON);

	install_footer_button(fNextButton);
	fNextButton->MakeDefault(true);

	// The panel gets its views before it goes into the window, so its
	// AllAttached() sees them all (InstallViews.h).
	InstallPanelView* panel = new InstallPanelView();
	BLayoutBuilder::Group<>(panel)
		.Add(fHeader)
		.AddGroup(B_VERTICAL, 0, 1.0f)
			.SetInsets(install_px(28), install_px(24), install_px(28), 0)
			.AddGroup(B_HORIZONTAL, install_px(16), 0.0f)
				.Add(fTryCard, 1.0f)
				.Add(fInstallCard, 1.0f)
			.End()
			.AddGlue()
			.Add(fHint, 0.0f)
		.End()
		.AddGroup(B_HORIZONTAL, install_px(10))
			.SetInsets(install_px(28), install_px(14), install_px(28),
				install_px(22))
			.AddGlue()
			.Add(fNextButton)
		.End();
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(panel);

	_InitCatalog(true);
	_UpdateStrings();

	if (install_full_screen()) {
		BAppearanceKit::set_window_glass(this, true);
		BAppearanceKit::set_window_shadow(this,
			BAppearanceKit::B_WINDOW_SHADOW_FULL);
	}
	install_place_panel(this);
	Show();
}
// SPDX-SnippetEnd


void
BootPromptWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case MSG_WELCOME_NEXT:
			// W4: Try R5 does what the old Try button did; Install R5
			// starts the installer, which takes the same place.
			be_app->PostMessage(fInstallCard->Value() == B_CONTROL_ON
				? MSG_RUN_INSTALLER : MSG_BOOT_DESKTOP);
			break;

		case MSG_HAND_OVER_STARTED:
			// Nothing to choose while the installer starts.
			fTryCard->SetEnabled(false);
			fInstallCard->SetEnabled(false);
			fNextButton->SetEnabled(false);
			break;

		case MSG_HAND_OVER_ENDED:
			fTryCard->SetEnabled(true);
			fInstallCard->SetEnabled(true);
			fNextButton->SetEnabled(true);
			break;

		case B_LOCALE_CHANGED:
			// W1, W7: a language from the pill; BootPromptApp loaded the
			// new catalog. The texts change in place.
			_UpdateStrings();
			break;
// SPDX-SnippetEnd

		default:
			BWindow::MessageReceived(message);
	}
}


bool
BootPromptWindow::QuitRequested()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Full screen there is no window frame to close: restart and shut down
	// are the pill's power item (docs/design/INSTALLER.md, section 1a).
	if (install_full_screen())
		return false;
// SPDX-SnippetEnd

	// If the Deskbar is not running, then FirstBootPrompt is
	// is the only thing visible on the screen and that we won't
	// have anything else to show. In that case, it would make
	// sense to reboot the machine instead, but doing so without
	// a warning could be confusing.
	//
	// Rebooting is managed by BootPrompt.cpp.

	BAlert* alert = new(std::nothrow) BAlert(
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifdef HAIKU_DISTRO_COMPATIBILITY_OFFICIAL
// SPDX-SnippetEnd
		B_TRANSLATE_SYSTEM_NAME("Quit Haiku"),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#else
		B_TRANSLATE("Quit R5"),
#endif
// SPDX-SnippetEnd
		B_TRANSLATE("Are you sure you want to close this window? This will "
			"restart your system!"),
		B_TRANSLATE("Cancel"), B_TRANSLATE("Restart system"), NULL,
		B_WIDTH_AS_USUAL, B_STOP_ALERT);

	// If there is not enough memory to create the alert here, we may as
	// well try to reboot. There probably isn't much else to do anyway.
	if (alert != NULL) {
		alert->SetShortcut(0, B_ESCAPE);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// FirstBootPrompt runs as uid 0: only the person at the screen
		// answers (issue #5155).
		if (r5_admin_guard_alert(alert) != B_OK) {
			alert->Lock();
			alert->Quit();
			return false;
		}
		// SPDX-SnippetEnd

		if (alert->Go() == 0) {
			// User doesn't want to exit after all
			return false;
		}
	}

	// If deskbar is running, don't actually reboot: we are in test mode
	// (probably run by a developer manually).
	if (!be_roster->IsRunning(kDeskbarSignature))
		be_app->PostMessage(MSG_REBOOT_REQUESTED);

	return true;
}


void
BootPromptWindow::_InitCatalog(bool saveSettings)
{
	// Initilialize the Locale Kit
	BPrivate::ForceUnloadCatalog();

	if (!saveSettings)
		return;

	BString language;
	if (BLocaleRoster::Default()->GetCatalog()->GetLanguage(&language) == B_OK)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BPrivate::SetPreferredLanguage(language.String());
// SPDX-SnippetEnd
}


void
BootPromptWindow::_UpdateStrings()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The texts of section 1a. English, translated through FirstBootPrompt's
	// catalog.
	fHeader->SetSubtitle(B_TRANSLATE("R5 Operating System"));
	fHeader->SetTitle(B_TRANSLATE("Try or install R5"));
	fTryCard->SetLabel(B_TRANSLATE("Try R5"));
	fInstallCard->SetLabel(B_TRANSLATE("Install R5"));
	fHint->SetText(B_TRANSLATE(
		"Change the language and keyboard at the top right."));
	fNextButton->SetLabel(B_TRANSLATE("Next"));
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BBitmap*
BootPromptWindow::_CardIcon(const char* name) const
{
	BResources* resources = BApplication::AppResources();
	if (resources == NULL)
		return NULL;
	size_t size = 0;
	const uint8* data = (const uint8*)resources->LoadResource('VICN', name,
		&size);
	if (data == NULL)
		return NULL;
	float side = install_px(kCardIcon);
	BBitmap* icon = new(std::nothrow) BBitmap(BRect(0, 0, side - 1, side - 1),
		0, B_RGBA32);
	if (icon == NULL || icon->InitCheck() != B_OK
		|| BIconUtils::GetVectorIcon(data, size, icon) != B_OK) {
		delete icon;
		return NULL;
	}
	return icon;
}
// SPDX-SnippetEnd
