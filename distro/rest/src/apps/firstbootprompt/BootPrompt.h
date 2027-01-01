/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2020, Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
#ifndef BOOT_PROMPT_APP_H
#define BOOT_PROMPT_APP_H

#include <Application.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <String.h>
// SPDX-SnippetEnd

#include "BootPromptWindow.h"

enum {
	MSG_BOOT_DESKTOP	= 'dktp',
	MSG_RUN_INSTALLER	= 'inst',
	MSG_REBOOT_REQUESTED	= 'rebt'
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
enum {
	// The installer showed no window within 10 seconds of "Install R5"
	// (docs/design/INSTALLER.md, section 1a).
	MSG_HAND_OVER_TIMEOUT	= 'r5ho',
	// Looks again whether the installer that was closed has gone.
	MSG_OLD_INSTALLER_TICK	= 'r5oi'
};
// SPDX-SnippetEnd

extern const char* kAppSignature;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class BMessageRunner;
class BWindow;
// SPDX-SnippetEnd


class BootPromptApp : public BApplication {
public:
								BootPromptApp();

	virtual	void				MessageReceived(BMessage* message);
			bool				QuitRequested();
	virtual	void				ReadyToRun();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
private:
			bool				_InstalledWithoutLocale();
			bool				_ApplySetupChoices(BString& _language);
			void				_StartPill(bool welcome = true);
			void				_QuitPill();
			team_id				_InstallerTeam(bool* jobKnown = NULL);
			bool				_InstallerJobHolds(team_id team, bool* known);
			bool				_InstallerChecks(team_id team);
			bool				_WaitForOldInstaller();
			void				_StopWaitingForOldInstaller();

			BWindow*			fBackdrop;
			BootPromptWindow*	fWindow;
			BMessageRunner*		fHandOver;
			team_id				fClosedInstaller;
			team_id				fOldInstaller;
			bigtime_t			fOldInstallerSince;
			bigtime_t			fOldInstallerQuietSince;
			bigtime_t			fOldInstallerKilledAt;
			bigtime_t			fOldInstallerGoneSince;
			bool				fOldInstallerChecking;
			BMessageRunner*		fOldInstallerTick;
// SPDX-SnippetEnd
};


#endif // BOOT_PROMPT_APP_H
