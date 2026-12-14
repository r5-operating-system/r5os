/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>
 * Copyright 2020, Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "BootPrompt.h"

#include <stdlib.h>

#include <Catalog.h>
#include <LaunchRoster.h>
#include <Locale.h>

#include <syscalls.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>

#include <CopyEngine.h>
#include <Directory.h>
#include <driver_settings.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <LocaleRoster.h>
#include <MessageRunner.h>
#include <MutableLocaleRoster.h>
#include <Path.h>
#include <Roster.h>
#include <TimeZone.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <R5Admin.h>
#include <R5InstallerDeskbar.h>

#include "InstallViews.h"
#include "LanguageKeymap.h"
#include "tracker_private.h"


namespace BPrivate {
	void ForceUnloadCatalog();
};


// How long the welcome screen waits for the installer's window after
// "Install R5" (docs/design/INSTALLER.md, section 1a, W4).
static const bigtime_t kHandOverTimeout = 10000000;
// How long Try R5 waits for the pill to quit before the sign in starts.
static const int32 kPillQuitTries = 30;
// What R5 Setup for Windows took from Windows: the time zone, the keymap,
// the language and the account's login (R5_SETUP_CHOICES_PATH in
// distro/installcore/R5InstallLayout.h, one copy after #5502). Root's
// alone; _InstalledWithoutLocale() writes them and removes the file.
static const char* kSetupChoicesPath = "/boot/system/settings/r5-setup-choices";
// The files the installer's _CarrySettings() and _SetClock() write for
// root and for the person.
static const char* const kCarriedSettings[] = {
	"Locale settings", "Time settings", "Key_map"
};


// The owner of \a folder gets \a name in it, so the person can change it
// later (see _InstalledWithoutLocale()).
static void
own_settings_file(const char* folder, const char* name)
{
	struct stat st;
	int fd = r5_admin_open_nofollow(folder, name, O_RDONLY);
	if (fd < 0)
		return;
	if (stat(folder, &st) == 0)
		r5_admin_set_owner(fd, st.st_uid, st.st_gid, 0644);
	close(fd);
}


// A login as R5 Setup wrote it: one path component of letters, digits,
// '_', '-' and '.' (r5_install_check_login_name() refused anything else).
static bool
setup_login_usable(const BString& login)
{
	if (login.IsEmpty() || login.Length() > 32 || login == "."
		|| login == "..") {
		return false;
	}
	for (int32 i = 0; i < login.Length(); i++) {
		char c = login[i];
		if (!isalnum((unsigned char)c) && c != '_' && c != '-' && c != '.')
			return false;
	}
	return true;
}
// SPDX-SnippetEnd


static int sExitValue;


int
main(int, char **)
{
	BootPromptApp app;
	app.Run();
	return sExitValue;
}


// #pragma mark -


const char* kAppSignature = "application/x-vnd.Haiku-FirstBootPrompt";


BootPromptApp::BootPromptApp()
	:
	BApplication(kAppSignature)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	,
	fBackdrop(NULL),
	fWindow(NULL),
	fHandOver(NULL)
// SPDX-SnippetEnd
{
}


void
BootPromptApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		// Booting the desktop or running the installer both result
		// in sending a B_QUIT_REQUESTED message that ultimately
		// closes the FirstBootPrompt window. However, according to
		// BootPromptWindow::QuitRequested(), if the BootPromptWindow
		// is not running on a desktop and the user decides to close
		// the window using the button, the user will be asked if
		// they wish to reboot their system.
		//
		// Asking that in the former scenarios would not make much
		// sense. "dont_reboot" explicitly states that the user does
		// not wish to reboot their system, which suppresses the
		// confirm box.
		case MSG_BOOT_DESKTOP:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The pill is Deskbar in installer mode; the session that the
			// sign in starts brings its own Deskbar, and Deskbar is
			// B_EXCLUSIVE_LAUNCH, so the pill must be gone first.
			_QuitPill();
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BLaunchRoster().Target("login");
// SPDX-SnippetEnd
			sExitValue = 1;

			PostMessage(B_QUIT_REQUESTED);
			break;
		}
		case MSG_RUN_INSTALLER:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The installer is already on its way (W4).
			if (fHandOver != NULL)
				break;
// SPDX-SnippetEnd
			BLaunchRoster().Target("installer");
			sExitValue = 0;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (install_full_screen() && fWindow != NULL) {
				// W4: the welcome screen stays until the installer's
				// window is in front of it (R5_INSTALLER_SHOWN), so the
				// bare desktop never shows. If the installer shows no
				// window in time, crashed or not, the welcome screen
				// goes anyway and does not stay frozen.
				fWindow->PostMessage(MSG_HAND_OVER_STARTED);
				BMessage timeout(MSG_HAND_OVER_TIMEOUT);
				fHandOver = new BMessageRunner(BMessenger(this), &timeout,
					kHandOverTimeout, 1);
				syslog(LOG_INFO, "FirstBootPrompt: waiting for the "
					"installer's window\n");
				break;
			}
// SPDX-SnippetEnd
			PostMessage(B_QUIT_REQUESTED);
			break;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case R5_INSTALLER_SHOWN:
			// Also after the hand-over timed out: the installer may have
			// registered just after the check there, and two full-screen
			// panels must never stay (round 2 of the #5023 review).
			// When the timeout came first, it switched the pill back to the
			// welcome items.
			if (fHandOver == NULL)
				_StartPill(false);
			delete fHandOver;
			fHandOver = NULL;
			syslog(LOG_INFO, "FirstBootPrompt: the installer's window is "
				"on screen, the welcome screen quits\n");
			be_app_messenger.SendMessage(B_QUIT_REQUESTED);
			break;

		case R5_INSTALLER_PILL_SHOWN:
			// The pill took the focus when its window showed: the welcome
			// screen takes it back, so Enter works at once (W6). Not while
			// the installer takes over.
			if (fWindow != NULL && fHandOver == NULL)
				fWindow->Activate();
			break;

		case MSG_HAND_OVER_TIMEOUT:
		{
			delete fHandOver;
			fHandOver = NULL;
			if (be_roster->IsRunning(R5_INSTALLER_SIGNATURE)) {
				// Slow, not gone: its window comes in front later.
				syslog(LOG_WARNING, "FirstBootPrompt: no installer window "
					"after %d seconds (installer still running), the "
					"welcome screen quits\n",
					(int)(kHandOverTimeout / 1000000));
				PostMessage(B_QUIT_REQUESTED);
				break;
			}
			// The installer crashed or never started: the welcome screen
			// stays and can be used again, and the pill goes back to its
			// welcome items (independent review of #5023).
			syslog(LOG_WARNING, "FirstBootPrompt: no installer window "
				"after %d seconds (installer not running), the welcome "
				"screen stays\n", (int)(kHandOverTimeout / 1000000));
			_StartPill();
			if (fWindow != NULL) {
				fWindow->PostMessage(MSG_HAND_OVER_ENDED);
				fWindow->Activate();
			}
			break;
		}

		case B_LOCALE_CHANGED:
			// A language from the pill (W1): load the new catalog, then the
			// welcome screen shows its texts in that language, in place.
			BLocaleRoster::Default()->Refresh();
			BPrivate::ForceUnloadCatalog();
			if (fWindow != NULL)
				fWindow->PostMessage(message);
			break;

		case R5_WELCOME_TRY_R5:
			// Try R5 from the pill while the installer starts (round 2 of
			// the #5023 review): the installer must not come up over Sign
			// in, so its launch target stops; it has no window yet.
			if (fHandOver != NULL) {
				delete fHandOver;
				fHandOver = NULL;
				BLaunchRoster().StopTarget("installer");
				syslog(LOG_INFO, "FirstBootPrompt: Try R5 from the pill "
					"while the installer starts, stopped the installer\n");
			}
			// Then Try R5 as the welcome screen's own card does it.
			PostMessage(MSG_BOOT_DESKTOP);
			break;
// SPDX-SnippetEnd

		case MSG_REBOOT_REQUESTED:
		{
			_kern_shutdown(true);
			sExitValue = -1;
			break;
		}

		default:
			BApplication::MessageReceived(message);
	}
}


void
BootPromptApp::ReadyToRun()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The welcome screen (docs/design/INSTALLER.md, section 1a): full
	// screen on the installation media, with the wallpaper and the pill
	// as the installer has them.
	if (_InstalledWithoutLocale())
		return;
	if (install_full_screen()) {
		fBackdrop = new InstallBackdrop();
		fBackdrop->Show();
		_StartPill();
	}
	fWindow = new BootPromptWindow();
// SPDX-SnippetEnd

}


bool
BootPromptApp::QuitRequested()
{
	// Override the default QuitRequested because we don't want to ask the
	// window. The window QuitRequested is used when closing the window, and
	// offers to reboot the system. When we get here, it means we got the
	// message from one of the Desktop/Installer buttons and we should just
	// exit.
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
BootPromptApp::_InstalledWithoutLocale()
{
	// Haiku's first-boot rule (data/launch/user) also starts FirstBootPrompt
	// on an installed system, as uid 0 before Sign in, when its "Locale
	// settings" is missing: the installer had none to carry, or it was
	// deleted. The welcome screen is only for the installation medium
	// (independent review of #5023, lead: A): write the current language
	// as Locale settings and go to Sign in, without a window. Run by hand
	// on a desktop (Tracker running) it keeps Haiku's test window.
	if (geteuid() != 0 || r5_is_live_medium()
		|| be_roster->IsRunning(kTrackerSignature)) {
		return false;
	}

	BString language;
	if (!_ApplySetupChoices(language)) {
		language = BPrivate::FirstPreferredLanguage();
		BPrivate::SetPreferredLanguage(language.String());
	}

	// The roster wrote the file as uid 0. It belongs to whoever owns the
	// settings folder, so Settings, Language can write it later: the
	// administrator, or uid 0 before the first Sign in, whose move to a
	// uid of 1000 or more takes the folder's files along
	// (AccountAdmin.cpp, own_tree() of config/settings).
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK) {
		for (size_t i = 0; i < B_COUNT_OF(kCarriedSettings); i++)
			own_settings_file(path.Path(), kCarriedSettings[i]);
	}

	syslog(LOG_INFO, "FirstBootPrompt: installed system without Locale "
		"settings, wrote language %s and starts Sign in\n",
		language.String());
	BLaunchRoster().Target("login");
	sExitValue = 1;
	PostMessage(B_QUIT_REQUESTED);
	return true;
}


/*!	R5 Setup for Windows (docs/design/WINDOWS-SETUP.md, S10) cannot write
	BMessages, so it leaves Windows' time zone, keymap and language in
	kSetupChoicesPath. They are written here as the installer's
	_CarrySettings() and _SetClock() write them: root's Locale settings,
	Time settings and Key_map through the Locale Kit and the Keymap code,
	then copied into the person's own settings. A value R5 does not know is
	left out; a keymap that is not there becomes US-International. Returns
	false when there is no such file; \a _language is the language written.
*/
bool
BootPromptApp::_ApplySetupChoices(BString& _language)
{
	void* handle = load_driver_settings(kSetupChoicesPath);
	if (handle == NULL)
		return false;
	BString language = get_driver_parameter(handle, "language", "", "");
	BString zone = get_driver_parameter(handle, "timezone", "", "");
	BString keymap = get_driver_parameter(handle, "keymap", "", "");
	BString login = get_driver_parameter(handle, "login", "", "");
	unload_driver_settings(handle);

	if (language.IsEmpty())
		language = BPrivate::FirstPreferredLanguage();
	BPrivate::SetPreferredLanguage(language.String());
	_language = language;

	BTimeZone timeZone(zone.String());
	if (!zone.IsEmpty() && timeZone.InitCheck() == B_OK) {
		BPrivate::MutableLocaleRoster::Default()->SetDefaultTimeZone(
			timeZone);
		// InitRealTimeClockJob already ran without Time settings: this
		// start gets the zone now, the next ones from the file.
		_kern_set_timezone(timeZone.OffsetFromGMT(), zone.String(),
			zone.Length());
	} else
		zone = "";

	BPath keymaps;
	entry_ref ref;
	if (keymap.IsEmpty() || keymap.FindFirst('/') >= 0)
		keymap = "US-International";
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &keymaps) == B_OK
		&& keymaps.Append("Keymaps") == B_OK) {
		BPath file(keymaps.Path(), keymap.String());
		if (get_ref_for_path(file.Path(), &ref) != B_OK
			|| !BEntry(&ref).Exists()) {
			keymap = "US-International";
			file.SetTo(keymaps.Path(), keymap.String());
			get_ref_for_path(file.Path(), &ref);
		}
		BPrivate::UseKeymap(ref);
	}

	// The person's own copies, as _CarrySettings() makes them: the home
	// R5 Setup renamed for this login (home/users/<login>).
	BPath settings;
	if (setup_login_usable(login)
		&& find_directory(B_USER_SETTINGS_DIRECTORY, &settings) == B_OK) {
		BPath home("/boot/home/users", login.String());
		BPath personal(home.Path(), "config/settings");
		struct stat st;
		if (lstat(home.Path(), &st) == 0 && S_ISDIR(st.st_mode)
			&& create_directory(personal.Path(), 0755) == B_OK) {
			for (size_t i = 0; i < B_COUNT_OF(kCarriedSettings); i++) {
				BPath source(settings.Path(), kCarriedSettings[i]);
				BPath target(personal.Path(), kCarriedSettings[i]);
				if (!BEntry(source.Path()).Exists())
					continue;
				status_t status = BPrivate::BCopyEngine(
					BPrivate::BCopyEngine::UNLINK_DESTINATION)
					.CopyEntry(source.Path(), target.Path());
				if (status == B_OK)
					own_settings_file(personal.Path(), kCarriedSettings[i]);
				syslog(LOG_INFO, "FirstBootPrompt: %s to %s: %s\n",
					kCarriedSettings[i], personal.Path(), strerror(status));
			}
		}
	}

	if (unlink(kSetupChoicesPath) != 0) {
		syslog(LOG_ERR, "FirstBootPrompt: cannot remove %s: %s\n",
			kSetupChoicesPath, strerror(errno));
	}
	syslog(LOG_INFO, "FirstBootPrompt: R5 Setup's choices: language %s, "
		"time zone %s, keymap %s\n", language.String(),
		zone.IsEmpty() ? "(none)" : zone.String(), keymap.String());
	return true;
}


void
BootPromptApp::_StartPill(bool welcome)
{
	// Deskbar in installer mode with the welcome screen's items, or with
	// the installer's when "welcome" is false. A pill
	// that already runs (back from the installer's Cancel) gets the
	// arguments as B_ARGV_RECEIVED and switches (R5InstallerDeskbar.h).
	BPath path;
	entry_ref ref;
	if (find_directory(B_SYSTEM_DIRECTORY, &path) != B_OK
		|| path.Append("Deskbar") != B_OK
		|| get_ref_for_path(path.Path(), &ref) != B_OK) {
		syslog(LOG_ERR, "FirstBootPrompt: no Deskbar for the pill\n");
		return;
	}
	const char* args[] = { R5_INSTALLER_DESKBAR_ARGUMENT,
		R5_INSTALLER_WELCOME_ARGUMENT };
	status_t status = be_roster->Launch(&ref, welcome ? 2 : 1, args);
	if (status != B_OK && status != B_ALREADY_RUNNING) {
		syslog(LOG_ERR, "FirstBootPrompt: the pill did not start: %s\n",
			strerror(status));
	}
}


void
BootPromptApp::_QuitPill()
{
	if (!install_full_screen() || !be_roster->IsRunning(kDeskbarSignature))
		return;
	BMessenger(kDeskbarSignature).SendMessage(B_QUIT_REQUESTED);
	for (int32 i = 0; i < kPillQuitTries
			&& be_roster->IsRunning(kDeskbarSignature); i++) {
		snooze(100000);
	}
	if (be_roster->IsRunning(kDeskbarSignature)) {
		syslog(LOG_ERR, "FirstBootPrompt: the pill is still running after "
			"%d seconds; the session's Deskbar cannot start\n",
			(int)(kPillQuitTries / 10));
	} else
		syslog(LOG_INFO, "FirstBootPrompt: the pill quit before Try R5\n");
}
// SPDX-SnippetEnd
