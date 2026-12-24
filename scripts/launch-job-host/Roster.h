/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <Entry.h>
#include <Messenger.h>


struct app_info {
	entry_ref ref;
	team_id team;
	port_id port;
};


class BRoster {
public:
	class Private {
	public:
		// the team of the next launch, or an error
		static int32 sNextTeam;

		status_t Launch(const char*, entry_ref*, void*, int,
			const char* const*, const char**, team_id* team, thread_id*,
			port_id*, uint32*, bool)
		{
			if (sNextTeam < 0)
				return sNextTeam;
			*team = sNextTeam;
			return B_OK;
		}
		status_t IsAppRegistered(entry_ref*, team_id, uint32, bool*,
			app_info*) { return B_OK; }
	};

	status_t GetRunningAppInfo(team_id, app_info*) { return B_ERROR; }
};

extern BRoster* be_roster;
