/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The holds that keep the screen on or the computer awake
 * (docs/design/KEEP-SCREEN-ON.md): the power service's list.
 */
#ifndef _POWER_HOLDS_H
#define _POWER_HOLDS_H


#include <image.h>
#include <Locker.h>
#include <OS.h>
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
				// "_token" is the sender's own number for the hold, or
				// below 0: then the service chooses one
			status_t			Remove(const r5_admin_sender& sender,
									int32 token);
			void				Get(const r5_admin_sender& sender,
									BMessage* reply);

			std::set<uid_t>		DropGone();
				// drops the holds of teams that quit, crashed or ran
				// exec(); returns the accounts that lost one
			bool				Holds(uid_t uid, uint32 flag);
				// a hold with "flag" of the account "uid"
			std::set<uid_t>		Accounts(uint32 flag);
				// every account that has a hold with "flag"

private:
			struct Hold {
				int32			token;
				team_id			team;
				image_id		image;
					// the team's program when it took the hold; another
					// one after exec() holds nothing
				uid_t			uid;
				uint32			flags;
				BString			name;
				BString			reason;
			};

			int32				_IndexOf(team_id team, int32 token) const;
	static	image_id			_ProgramImage(team_id team, BString* name);
	static	BString				_CleanReason(const char* reason);
			void				_Log(const char* format, ...)
									__attribute__((format(printf, 2, 3)));

			BLocker				fLock;
			std::vector<Hold>	fHolds;
			int32				fNextToken;
			bigtime_t			fLogWindow;
			int32				fLogCount;
};


#endif	// _POWER_HOLDS_H
