/*
 * Copyright 2020, Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 * Copyright 2015, Axel Dörfler <axeld@pinc-software.de>
 * Copyright 2009, Stephan Aßmus <superstippi@gmx.de>
 * Copyright 2005, Jérôme DUVAL.
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


#include "InstallerApp.h"

#include <unistd.h>

#include <Alert.h>
#include <Roster.h>
#include <TextView.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <WindowEffects.h>

#include <LaunchRoster.h>
#include <LocaleRoster.h>
#include <R5InstallerDeskbar.h>

#include "InstallViews.h"
// SPDX-SnippetEnd

#include <syscalls.h>

#include "tracker_private.h"
#include "Utility.h"


static const uint32 kMsgAgree = 'agre';
static const uint32 kMsgNext = 'next';

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerApp"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
namespace BPrivate {
	void ForceUnloadCatalog();
}
// SPDX-SnippetEnd


int main(int, char **)
{
	InstallerApp installer;
	installer.Run();
	return 0;
}


InstallerApp::InstallerApp()
	:
	BApplication("application/x-vnd.Haiku-Installer")
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	,
	fEULAWindow(NULL),
	fBackdrop(NULL)
// SPDX-SnippetEnd
{
}


void
InstallerApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgAgree:
			fEULAWindow->PostMessage(B_QUIT_REQUESTED);
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgNext:
			// After the EULA: the R5 installer window.
			new InstallWindow();
			break;
		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			// The pulsing pebble follows the window effects.
			for (int32 i = 0; BWindow* window = WindowAt(i); i++)
				window->PostMessage(message);
			break;
		case B_LOCALE_CHANGED:
		{
			// A language from the pill (step 2): load the new catalog,
			// then the installer window builds itself again in that
			// language, on the same screen (owner, 7 Dec 2026).
			BLocaleRoster::Default()->Refresh();
			BLocaleRoster::Default()->ApplySettings(message);
			BPrivate::ForceUnloadCatalog();
			BMessage rebuild(R5_INSTALL_REBUILD);
			for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
				if (dynamic_cast<InstallWindow*>(window) != NULL)
					window->PostMessage(&rebuild);
			}
			break;
		}
		case B_KEY_MAP_LOADED:
			// A keymap from the pill: the location step marks it (issue
			// #5222).
			for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
				if (dynamic_cast<InstallWindow*>(window) != NULL)
					window->PostMessage(message);
			}
			break;
		case R5_INSTALLER_TRY_R5:
			// "Try R5 without installing" in the pill's menu.
			for (int32 i = 0; BWindow* window = WindowAt(i); i++) {
				if (dynamic_cast<InstallWindow*>(window) != NULL)
					window->PostMessage(message);
			}
			break;
// SPDX-SnippetEnd

		default:
			BApplication::MessageReceived(message);
	}
}


void
InstallerApp::ReadyToRun()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if 0
	// Show the EULA first.
	fEULAWindow = new EULAWindow();
#else
	// R5: "Before you install" is the first screen of the installer
	// window and replaces Haiku's README window (owner, 7 Dec 2026).
	fEULAWindow = NULL;
// SPDX-SnippetEnd
	// Show the installer window without EULA.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (install_full_screen()) {
		// Full screen (step 2): the wallpaper behind the panel.
		fBackdrop = new InstallBackdrop();
		fBackdrop->Show();
	}
	new InstallWindow();
	if (install_full_screen()) {
		// The welcome screen stayed in place until now (section 1a, W4):
		// the installer's window is in front of it, so it can go.
		BMessenger(R5_WELCOME_SIGNATURE).SendMessage(R5_INSTALLER_SHOWN);
	}
// SPDX-SnippetEnd
#endif
}


void
InstallerApp::Quit()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Nothing starts any more when the computer restarts or shuts down (#5915).
	if (InstallWindow::ShuttingDown()) {
		BApplication::Quit();
		return;
	}
// SPDX-SnippetEnd

	BApplication::Quit();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Tracker, not Deskbar, tells the desktop from the welcome screen of
	// the installation media: there Deskbar runs in installer mode as the
	// pill (step 2). The pill goes with the installer.
	if (!be_roster->IsRunning(kTrackerSignature)) {
		// Back to the welcome screen (Cancel): the pill stays, and the
		// welcome screen switches it to its own items (section 1a).
		bool toWelcome = !CurrentMessage()->GetBool("install_complete")
			&& !CurrentMessage()->GetBool("try_r5")
			&& !be_roster->IsRunning("application/x-vnd.Haiku-Login");
		app_info info;
		if (!toWelcome
			&& be_roster->GetAppInfo(kDeskbarSignature, &info) == B_OK) {
			BMessenger(kDeskbarSignature).SendMessage(B_QUIT_REQUESTED);
			for (int32 i = 0; i < 30 && be_roster->IsRunning(
					kDeskbarSignature); i++) {
				snooze(100000);
			}
		}
// SPDX-SnippetEnd
		if (CurrentMessage()->GetBool("install_complete")) {
			// Synchronize disks
			sync();

			if (Utility::IsReadOnlyVolume("/boot")) {
				// Unblock CD tray, and eject the CD
				Utility::BlockMedia("/boot", false);
				Utility::EjectMedia("/boot");
			}

			// Quickly reboot without touching anything
			// on disk (which we might just have ejected)
			_kern_shutdown(true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		} else if (CurrentMessage()->GetBool("try_r5")) {
			// "Try R5 without installing": the desktop of the
			// installation media, as FirstBootPrompt's "Try R5" starts it.
			BLaunchRoster().Target("login");
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		} else if (!be_roster->IsRunning(
				"application/x-vnd.Haiku-Login")) {
			// Live Try/Install: Installer cancelled and Deskbar is
			// not running. Log out also stops Deskbar; if Sign in is
			// up, do not reopen FirstBootPrompt.
// SPDX-SnippetEnd
			be_roster->Launch("application/x-vnd.Haiku-FirstBootPrompt");
		}
	}
}
