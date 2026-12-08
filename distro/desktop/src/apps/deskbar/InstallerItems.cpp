/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Deskbar's installer mode (docs/design/INSTALLER.md, step 2). The language
 * list, the keymap that goes with a language and the change of the keymap
 * are the welcome screen's own (src/apps/firstbootprompt/LanguageKeymap.cpp,
 * built into Deskbar too).
 */


#include "InstallerItems.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>

#include <Application.h>
#include <Catalog.h>
#include <Collator.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Font.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Node.h>
#include <ObjectList.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <LaunchRoster.h>
#include <Roster.h>

#include <R5InstallerDeskbar.h>

#include "BarApp.h"
#include "LanguageKeymap.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerItems"


namespace R5Deskbar {


static bool sInstallerBusy = false;
static bool sInstallerLanguage = true;
static bool sInstallerWelcome = false;
static bool sInstallerRecovery = false;
static bool sRecoverySignedIn = false;

static const char* kTerminalSignature = "application/x-vnd.Haiku-Terminal";
static const char* kDriveSetupSignature = "application/x-vnd.Haiku-DriveSetup";
static const char* kDefaultKeymap = "US-International";


static bool
installer_running()
{
	return be_roster->IsRunning(R5_INSTALLER_SIGNATURE);
}


bool
InstallerBusy()
{
	return sInstallerBusy;
}


void
SetInstallerBusy(bool busy)
{
	sInstallerBusy = busy;
}


bool
InstallerLanguageAllowed()
{
	return sInstallerLanguage;
}


bool
InstallerWelcome()
{
	return sInstallerWelcome;
}


void
SetInstallerWelcome(bool welcome)
{
	// The welcome screen writes nothing; an installer that stopped or
	// crashed may have left the pill busy.
	sInstallerWelcome = welcome;
	sInstallerBusy = false;
	sInstallerLanguage = true;
}


bool
InstallerRecovery()
{
	return sInstallerRecovery;
}


void
SetInstallerRecovery(bool recovery)
{
	sInstallerRecovery = recovery;
	sRecoverySignedIn = false;
}


static void
add_recovery_menu_items(BMenu* menu)
{
	// Owner, 8 Dec 2026: Terminal, DriveSetup and Restart, nothing else.
	// Terminal and DriveSetup run as root, so they wait for an
	// administrator; Restart always works.
	BMenuItem* item = new BMenuItem(B_TRANSLATE("Terminal"),
		new BMessage(kMsgInstallerTerminal));
	item->SetTarget(be_app);
	item->SetEnabled(sRecoverySignedIn);
	menu->AddItem(item);

	item = new BMenuItem(B_TRANSLATE("DriveSetup"),
		new BMessage(kMsgInstallerDriveSetup));
	item->SetTarget(be_app);
	item->SetEnabled(sRecoverySignedIn);
	menu->AddItem(item);

	menu->AddSeparatorItem();

	BMessage* restart = new BMessage(kRebootSystem);
	restart->AddBool("confirm", false);
	item = new BMenuItem(B_TRANSLATE("Restart"), restart);
	item->SetTarget(be_app);
	menu->AddItem(item);
}


void
AddInstallerMenuItems(BMenu* menu)
{
	if (sInstallerRecovery) {
		add_recovery_menu_items(menu);
		return;
	}

	// Answers 15 and 17, P20: three items, gray while the disk is written.
	const char* labels[] = {
		B_TRANSLATE("Try R5 without installing"),
		B_TRANSLATE("Terminal"),
		B_TRANSLATE("DriveSetup")
	};
	const uint32 what[] = { kMsgInstallerTryR5, kMsgInstallerTerminal,
		kMsgInstallerDriveSetup };
	// W3: on the welcome screen Try R5 is a card, not a menu item.
	// An installer that crashed while it wrote leaves the pill busy; then
	// "Try R5 without installing" is the way out and stays enabled.
	bool busy = sInstallerBusy && installer_running();
	for (int32 i = sInstallerWelcome ? 1 : 0; i < 3; i++) {
		BMenuItem* item = new BMenuItem(labels[i], new BMessage(what[i]));
		item->SetTarget(be_app);
		item->SetEnabled(!busy);
		menu->AddItem(item);
	}
}


// #pragma mark - Labels


static BString
current_keymap_name()
{
	BString name;
	entry_ref ref;
	if (BPrivate::GetCurrentKeymapRef(ref) == B_OK) {
		BNode node(&ref);
		node.ReadAttrString("keymap:name", &name);
	}
	if (name.IsEmpty())
		name = kDefaultKeymap;
	return name;
}


BString
InstallerLanguageLabel()
{
	// "en_US" and "pt-BR" show their language: EN, PT.
	BString code = BPrivate::FirstPreferredLanguage();
	int32 end = code.FindFirst('_');
	int32 dash = code.FindFirst('-');
	if (end < 0 || (dash >= 0 && dash < end))
		end = dash;
	if (end >= 0)
		code.Truncate(end);
	code.ToUpper();
	return code;
}


BString
InstallerKeymapLabel()
{
	// "US-International" shows US, "Swiss German" Swiss: the first word.
	BString name = current_keymap_name();
	int32 end = name.FindFirst('-');
	int32 space = name.FindFirst(' ');
	if (end < 0 || (space >= 0 && space < end))
		end = space;
	int32 bracket = name.FindFirst('(');
	if (end < 0 || (bracket >= 0 && bracket < end))
		end = bracket;
	if (end > 0)
		name.Truncate(end);
	return name;
}


// #pragma mark - Menus


static int
compare_items(const BMenuItem* a, const BMenuItem* b)
{
	static BCollator collator;
	return collator.Compare(a->Label(), b->Label());
}


static BPopUpMenu*
new_pop_up(const char* name)
{
	BPopUpMenu* menu = new BPopUpMenu(name, false, false);
	menu->SetAsyncAutoDestruct(true);
	return menu;
}


BPopUpMenu*
NewInstallerLanguageMenu()
{
	// The same languages as the welcome screen (LanguageKeymap.cpp),
	// each in its own name when the font has its letters.
	BPopUpMenu* menu = new_pop_up("language");
	BString current = BPrivate::FirstPreferredLanguage();

	BPrivate::LanguageChoiceList languages(20);
	BPrivate::GetWelcomeLanguages(*be_plain_font, languages);
	// English is built in and may have no catalog of its own.
	bool english = false;
	for (int32 i = 0; i < languages.CountItems(); i++) {
		if (languages.ItemAt(i)->code == "en")
			english = true;
	}
	BObjectList<BMenuItem> items(20);
	for (int32 i = 0; i < languages.CountItems(); i++) {
		const BPrivate::LanguageChoice* choice = languages.ItemAt(i);
		BMessage* message = new BMessage(kMsgInstallerLanguage);
		message->AddString("language", choice->code);
		BMenuItem* item = new BMenuItem(choice->name.String(), message);
		item->SetMarked(current == choice->code);
		items.AddItem(item);
	}
	if (!english) {
		BMessage* message = new BMessage(kMsgInstallerLanguage);
		message->AddString("language", "en");
		BMenuItem* item = new BMenuItem("English", message);
		item->SetMarked(current == "en");
		items.AddItem(item);
		items.SortItems(compare_items);
	}
	for (int32 i = 0; i < items.CountItems(); i++)
		menu->AddItem(items.ItemAt(i));
	menu->SetTargetForItems(be_app);
	return menu;
}


BPopUpMenu*
NewInstallerKeymapMenu()
{
	// As the welcome screen: every keymap in the system's Keymaps folder,
	// with its translated name.
	BPopUpMenu* menu = new_pop_up("keymap");
	BString current = current_keymap_name();

	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK
		|| path.Append("Keymaps") != B_OK) {
		return menu;
	}
	BDirectory directory(path.Path());
	BObjectList<BMenuItem> items(60);
	entry_ref ref;
	while (directory.GetNextRef(&ref) == B_OK) {
		BMessage* message = new BMessage(kMsgInstallerKeymap);
		message->AddRef("ref", &ref);
		BMenuItem* item = new BMenuItem(
			B_TRANSLATE_NOCOLLECT_ALL(ref.name, "KeymapNames", NULL),
			message);
		item->SetMarked(current == ref.name);
		items.AddItem(item);
	}
	items.SortItems(compare_items);
	for (int32 i = 0; i < items.CountItems(); i++)
		menu->AddItem(items.ItemAt(i));
	menu->SetTargetForItems(be_app);
	return menu;
}


BPopUpMenu*
NewInstallerPowerMenu()
{
	// The two choices of Sign in (LoginView), at once: the menu choice is
	// the question.
	BPopUpMenu* menu = new_pop_up("power");
	BMessage* restart = new BMessage(kRebootSystem);
	restart->AddBool("confirm", false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Restart"), restart));
	BMessage* shutDown = new BMessage(kShutdownSystem);
	shutDown->AddBool("confirm", false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Shut down"), shutDown));
	menu->SetTargetForItems(be_app);
	return menu;
}


// #pragma mark - Choices


static void
use_keymap_for_language(const char* code)
{
	// As the welcome screen: the keymap with the language's English name,
	// or US-International when there is no such keymap.
	BString name = BPrivate::KeymapNameForLanguage(code);

	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK
		|| path.Append("Keymaps") != B_OK) {
		return;
	}
	BPath keymapPath(path);
	entry_ref ref;
	if (keymapPath.Append(name.String()) != B_OK
		|| get_ref_for_path(keymapPath.Path(), &ref) != B_OK
		|| !BEntry(&ref).Exists()) {
		keymapPath = path;
		if (keymapPath.Append(kDefaultKeymap) != B_OK
			|| get_ref_for_path(keymapPath.Path(), &ref) != B_OK) {
			return;
		}
	}
	BPrivate::UseKeymap(ref);
}


static void
use_language(const char* code)
{
	// As the welcome screen: the preferred language and its formatting
	// conventions, then the keymap that goes with it. The installer hears
	// B_LOCALE_CHANGED and builds its screens again in the new language.
	BPrivate::SetPreferredLanguage(code);
	use_keymap_for_language(code);

	// Broadcast() leaves out the team that sends it: Deskbar's own menu
	// and labels change through the same message.
	BMessage changed(B_LOCALE_CHANGED);
	changed.AddString("language", code);
	be_app->PostMessage(&changed);
}


static void
launch(const char* signature, const char* fallback)
{
	status_t status = be_roster->Launch(signature);
	if (status == B_OK || status == B_ALREADY_RUNNING)
		return;
	BPath path;
	entry_ref ref;
	if (find_directory(B_SYSTEM_APPS_DIRECTORY, &path) == B_OK
		&& path.Append(fallback) == B_OK
		&& get_ref_for_path(path.Path(), &ref) == B_OK) {
		be_roster->Launch(&ref);
	}
}


void
HandleInstallerMessage(BMessage* message)
{
	switch (message->what) {
		case R5_INSTALLER_BUSY:
		{
			bool busy = message->GetBool("busy", false);
			bool language = message->GetBool("language", !busy);
			if (busy == sInstallerBusy && language == sInstallerLanguage)
				break;
			sInstallerBusy = busy;
			sInstallerLanguage = language;
			// the pill draws the language gray or not
			be_app->PostMessage(kRealignReplicants);
			break;
		}
		case kMsgInstallerTryR5:
			if (be_roster->IsRunning(R5_WELCOME_SIGNATURE)) {
				// Right after Install R5 the pill has the installer's
				// items while the welcome screen still waits for the
				// installer. The welcome screen does Try R5 as its own card
				// does and stops the installer (round 2 of the #5023
				// review).
				BMessenger(R5_WELCOME_SIGNATURE).SendMessage(
					R5_WELCOME_TRY_R5);
				break;
			}
			if (!installer_running()) {
				// No installer to ask: it crashed, or never showed its
				// window. Try R5 as the welcome screen starts it; the pill
				// goes, so the session's Deskbar can start (independent
				// review of #5023).
				syslog(LOG_WARNING, "Deskbar: Try R5 from the pill without "
					"an installer, starting Sign in\n");
				BLaunchRoster().Target("login");
				be_app->PostMessage(B_QUIT_REQUESTED);
				break;
			}
			// The installer asks first and does nothing while it writes.
			if (!sInstallerBusy) {
				BMessenger(R5_INSTALLER_SIGNATURE).SendMessage(
					R5_INSTALLER_TRY_R5);
			}
			break;
		case R5_RECOVERY_SIGNED_IN:
			if (sInstallerRecovery) {
				sRecoverySignedIn = message->GetBool("signed in", false);
				syslog(LOG_INFO, "Deskbar: recovery pill, Terminal and "
					"DriveSetup %s\n", sRecoverySignedIn ? "on" : "off");
			}
			break;
		case kMsgInstallerTerminal:
			if (sInstallerRecovery && !sRecoverySignedIn)
				break;
			if (!sInstallerBusy)
				launch(kTerminalSignature, "Terminal");
			break;
		case kMsgInstallerDriveSetup:
			if (sInstallerRecovery && !sRecoverySignedIn)
				break;
			// The installer sees DriveSetup start and quit (answer 24).
			if (!sInstallerBusy)
				launch(kDriveSetupSignature, "DriveSetup");
			break;
		case kMsgInstallerLanguage:
		{
			const char* code;
			if (sInstallerLanguage
				&& message->FindString("language", &code) == B_OK) {
				use_language(code);
			}
			break;
		}
		case kMsgInstallerKeymap:
		{
			entry_ref ref;
			if (message->FindRef("ref", &ref) == B_OK) {
				BPrivate::UseKeymap(ref);
				// the pill shows the new name
				be_app->PostMessage(kRealignReplicants);
			}
			break;
		}
	}
}


}	// namespace R5Deskbar
