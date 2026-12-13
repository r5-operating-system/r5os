/*
 * Copyright 2004-2008, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval
 *		Axel Doerfler, axeld@pinc-software.de
 */
#ifndef TEAM_MONITOR_WINDOW_H
#define TEAM_MONITOR_WINDOW_H


#include <Box.h>
#include <Button.h>
#include <HashMap.h>
#include <MessageFilter.h>
#include <OutlineListView.h>
#include <Window.h>

#include "TeamListItem.h"


class TeamDescriptionView;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The input_server runs as uid 0. The team monitor opens only on a person's
// desktop (not on Sign in, not behind the lock), lists and ends only that
// person's programs (an administrator: every program), and starts Terminal
// and the desktop through Login as that person, never as root.
struct TeamMonitorSession {
	bool			shown;
	uid_t			uid;
	bool			administrator;
	bool			othersSignedIn;
};

bool team_monitor_get_session(TeamMonitorSession& session);

// To Login's admin port (kTeamMonitorLaunchAction in LoginApp.h): string
// "program" ("terminal" or "desktop"), int32 "uid" of the shown person.
static const uint32 kTeamMonitorLaunchRequest = 'r5tm';
// SPDX-SnippetEnd

class TeamMonitorWindow : public BWindow {
public:
							TeamMonitorWindow();
	virtual					~TeamMonitorWindow();

	virtual void			MessageReceived(BMessage* message);
	virtual void			Show();
	virtual bool			QuitRequested();

			void			Enable();
			void			Disable();
			void			LocaleChanged();
			void			QuitTeam(TeamListItem* item);
			void			MarkUnquittableTeam(BMessage* message);
			bool			HandleKeyDown(BMessage* msg);

private:
			void			_UpdateList();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool			_RefreshSession();
			bool			_MayEndTeam(team_id team);
			bool			_MayForceReboot();
			bool			_SessionAppRunning(const char* signature) const;
			void			_LaunchInSession(const char* program);
			void			_FontsChanged();

			TeamMonitorSession	fSession;
			BButton*		fForceRebootButton;
// SPDX-SnippetEnd

			bool			fQuitting;
			BMessageRunner*	fUpdateRunner;
			BOutlineListView*	fListView;
			BButton*		fCancelButton;
			BButton*		fKillButton;
			BButton*		fQuitButton;
			BButton*		fRestartButton;
			TeamDescriptionView*	fDescriptionView;
			BList			fTeamQuitterList;
			HashMap<HashKey32<int32>, TeamListItem*>	fItemMap;
};

static const uint32 kMsgCtrlAltDelPressed = 'TMcp';
static const uint32 kMsgDeselectAll = 'TMds';
static const uint32 kMsgQuitFailed = 'TMqf';

#endif	// TEAM_MONITOR_WINDOW_H
