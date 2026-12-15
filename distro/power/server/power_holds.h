/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The holds that keep the screen on or the computer awake
 * (docs/design/KEEP-SCREEN-ON.md): the power service's list.
 */
#ifndef _POWER_HOLDS_H
#define _POWER_HOLDS_H


#include <Locker.h>
#include <String.h>
#include <SupportDefs.h>

#include <set>
#include <vector>


class BMessage;
struct r5_admin_sender;


/*!	Every call takes the list's own lock; none takes another lock, so a
	caller may hold its own while it calls.
*/
class PowerHolds {
public:
								PowerHolds();

			status_t			Add(const r5_admin_sender& sender,
									uint32 flags, const char* reason,
									int32* _token);
			status_t			Remove(const r5_admin_sender& sender,
									int32 token);
			void				Get(const r5_admin_sender& sender,
									BMessage* reply);

			bool				DropGone();
				// drops the holds of teams that quit or crashed; true when
				// one was dropped
			bool				Holds(uid_t uid, uint32 flag);
				// a hold with "flag" of the account "uid"
			std::set<uid_t>		Accounts(uint32 flag);
				// every account that has a hold with "flag"

private:
			struct Hold {
				int32			token;
				team_id			team;
				uid_t			uid;
				uint32			flags;
				BString			name;
				BString			reason;
			};

	static	BString				_ProgramName(team_id team);
	static	BString				_CleanReason(const char* reason);

			BLocker				fLock;
			std::vector<Hold>	fHolds;
			int32				fNextToken;
};


#endif	// _POWER_HOLDS_H
