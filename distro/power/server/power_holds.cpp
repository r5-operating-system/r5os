/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The holds that keep the screen on or the computer awake
 * (docs/design/KEEP-SCREEN-ON.md).
 */


#include "power_holds.h"

#include <string.h>
#include <syslog.h>

#include <Message.h>
#include <OS.h>
#include <PowerRoster.h>
#include <R5Admin.h>

#include <AutoLocker.h>
#include <PowerProtocol.h>


static const uint32 kKnownFlags = B_HOLD_DISPLAY_ON | B_HOLD_SYSTEM_AWAKE;


PowerHolds::PowerHolds()
	:
	fLock("power holds"),
	fNextToken(1)
{
}


/*!	Any program may take a hold for itself: keeping one's own screen on
	does not change the computer. The kernel named the team and the
	account; the holds count only while that account is on screen.
*/
status_t
PowerHolds::Add(const r5_admin_sender& sender, uint32 flags,
	const char* reason, int32* _token)
{
	if (flags == 0 || (flags & ~kKnownFlags) != 0 || reason == NULL
		|| sender.team < 0)
		return B_BAD_VALUE;

	BString name = _ProgramName(sender.team);
	BString cleanReason = _CleanReason(reason);

	AutoLocker<BLocker> _(fLock);
	size_t sameTeam = 0;
	for (size_t i = 0; i < fHolds.size(); i++) {
		if (fHolds[i].team == sender.team)
			sameTeam++;
	}
	if (sameTeam >= kPowerHoldsPerTeam || fHolds.size() >= kPowerHoldsMax)
		return B_BUSY;

	Hold hold;
	hold.token = fNextToken++;
	if (fNextToken <= 0)
		fNextToken = 1;
	hold.team = sender.team;
	hold.uid = sender.uid;
	hold.flags = flags;
	hold.name = name;
	hold.reason = cleanReason;
	fHolds.push_back(hold);
	*_token = hold.token;

	syslog(LOG_INFO, "power_daemon: hold %" B_PRId32 " by %s (team %"
		B_PRId32 ", uid %d), flags %#" B_PRIx32 "\n", hold.token,
		name.String(), sender.team, (int)sender.uid, flags);
	return B_OK;
}


//! Only the team that took a hold drops it.
status_t
PowerHolds::Remove(const r5_admin_sender& sender, int32 token)
{
	AutoLocker<BLocker> _(fLock);
	for (size_t i = 0; i < fHolds.size(); i++) {
		if (fHolds[i].token != token)
			continue;
		if (fHolds[i].team != sender.team)
			return B_NOT_ALLOWED;
		syslog(LOG_INFO, "power_daemon: hold %" B_PRId32 " released\n",
			token);
		fHolds.erase(fHolds.begin() + i);
		return B_OK;
	}
	return B_BAD_VALUE;
}


//! The holds of the sender's own account; uid 0 gets every account's.
void
PowerHolds::Get(const r5_admin_sender& sender, BMessage* reply)
{
	AutoLocker<BLocker> _(fLock);
	for (size_t i = 0; i < fHolds.size(); i++) {
		const Hold& hold = fHolds[i];
		if (sender.uid != 0 && hold.uid != sender.uid)
			continue;
		BMessage entry;
		entry.AddString("name", hold.name);
		entry.AddString("reason", hold.reason);
		entry.AddInt32("flags", (int32)hold.flags);
		entry.AddInt32("team", hold.team);
		entry.AddInt32("uid", (int32)hold.uid);
		reply->AddMessage("hold", &entry);
	}
}


/*!	A team that quit or crashed keeps no hold. Team numbers grow and are not
	reused soon, so a new program never takes over a dead team's hold.
*/
bool
PowerHolds::DropGone()
{
	AutoLocker<BLocker> _(fLock);
	bool dropped = false;
	for (size_t i = 0; i < fHolds.size();) {
		team_info info;
		if (get_team_info(fHolds[i].team, &info) != B_OK) {
			syslog(LOG_INFO, "power_daemon: hold %" B_PRId32 " dropped, "
				"team %" B_PRId32 " is gone\n", fHolds[i].token,
				fHolds[i].team);
			fHolds.erase(fHolds.begin() + i);
			dropped = true;
			continue;
		}
		i++;
	}
	return dropped;
}


bool
PowerHolds::Holds(uid_t uid, uint32 flag)
{
	AutoLocker<BLocker> _(fLock);
	for (size_t i = 0; i < fHolds.size(); i++) {
		if (fHolds[i].uid == uid && (fHolds[i].flags & flag) != 0)
			return true;
	}
	return false;
}


std::set<uid_t>
PowerHolds::Accounts(uint32 flag)
{
	std::set<uid_t> accounts;
	AutoLocker<BLocker> _(fLock);
	for (size_t i = 0; i < fHolds.size(); i++) {
		if ((fHolds[i].flags & flag) != 0)
			accounts.insert(fHolds[i].uid);
	}
	return accounts;
}


//! The file name of the team's program, as the Power page shows it.
/*static*/ BString
PowerHolds::_ProgramName(team_id team)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &info) == B_OK) {
		if (info.type != B_APP_IMAGE)
			continue;
		const char* leaf = strrchr(info.name, '/');
		return BString(leaf != NULL ? leaf + 1 : info.name);
	}
	return BString("?");
}


/*!	One short line: no control characters, at most kPowerHoldReasonMax
	bytes, cut between two UTF-8 characters.
*/
/*static*/ BString
PowerHolds::_CleanReason(const char* reason)
{
	size_t length = strnlen(reason, kPowerHoldReasonMax + 1);
	if (length > kPowerHoldReasonMax) {
		length = kPowerHoldReasonMax;
		while (length > 0 && ((uint8)reason[length] & 0xc0) == 0x80)
			length--;
	}
	BString clean(reason, length);
	for (int32 i = 0; i < clean.Length(); i++) {
		uint8 c = (uint8)clean[i];
		if (c < 0x20 || c == 0x7f)
			clean.SetByteAt(i, ' ');
	}
	return clean;
}
