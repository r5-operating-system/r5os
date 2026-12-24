/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The holds that keep the screen on or the computer awake
 * (docs/design/KEEP-SCREEN-ON.md).
 */


#include "power_holds.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>

#include <Message.h>
#include <OS.h>
#include <image.h>
#include <PowerRoster.h>
#include <R5Admin.h>

#include <AutoLocker.h>
#include <PowerProtocol.h>


static const uint32 kKnownFlags = B_HOLD_DISPLAY_ON | B_HOLD_SYSTEM_AWAKE;
static const bigtime_t kLogWindow = 60000000;
static const int32 kLogLinesPerWindow = 30;
	// a program that takes and drops holds in a loop does not fill the
	// syslog


PowerHolds::PowerHolds()
	:
	fLock("power holds"),
	fLogWindow(0),
	fLogCount(0)
{
	// Not 1: a BPowerHold from before a restart of the service must not
	// name a hold of the new one (milliseconds since boot keep growing).
	fNextToken = (int32)((system_time() / 1000) & 0x3fffffff) + 1;
}


/*!	Any program may take a hold for itself: keeping one's own screen on
	does not change the computer. The kernel named the team and the
	account; the holds count only while that account is on screen. An
	account has at most kPowerHoldsPerAccount, so one person's programs
	cannot fill the list for everyone.
*/
status_t
PowerHolds::Add(const r5_admin_sender& sender, uint32 flags,
	const char* reason, int32* _token)
{
	if (flags == 0 || (flags & ~kKnownFlags) != 0 || reason == NULL
		|| sender.team < 0)
		return B_BAD_VALUE;

	BString name;
	image_id image = _ProgramImage(sender.team, &name);
	if (image < 0)
		return B_BAD_VALUE;
	BString cleanReason = _CleanReason(reason);

	AutoLocker<BLocker> _(fLock);
	if (*_token >= 0) {
		int32 index = _IndexOf(sender.team, *_token);
		if (index >= 0 && fHolds[index].image == image)
			return B_BAD_VALUE;
		// The team ran exec() since: the old program holds nothing.
		if (index >= 0)
			fHolds.erase(fHolds.begin() + index);
	}
	size_t sameTeam = 0;
	size_t sameAccount = 0;
	for (size_t i = 0; i < fHolds.size(); i++) {
		if (fHolds[i].team == sender.team)
			sameTeam++;
		if (fHolds[i].uid == sender.uid)
			sameAccount++;
	}
	if (sameTeam >= kPowerHoldsPerTeam
		|| sameAccount >= kPowerHoldsPerAccount
		|| fHolds.size() >= kPowerHoldsMax)
		return B_BUSY;

	Hold hold;
	hold.token = *_token;
	if (hold.token < 0) {
		hold.token = fNextToken++;
		if (fNextToken <= 0)
			fNextToken = 1;
	}
	hold.team = sender.team;
	hold.image = image;
	hold.uid = sender.uid;
	hold.flags = flags;
	hold.name = name;
	hold.reason = cleanReason;
	fHolds.push_back(hold);
	*_token = hold.token;

	_Log("power_daemon: hold %" B_PRId32 " by %s (team %" B_PRId32
		", uid %d), flags %#" B_PRIx32 "\n", hold.token, name.String(),
		sender.team, (int)sender.uid, flags);
	return B_OK;
}


//! Only the team that took a hold drops it.
status_t
PowerHolds::Remove(const r5_admin_sender& sender, int32 token)
{
	AutoLocker<BLocker> _(fLock);
	int32 index = _IndexOf(sender.team, token);
	if (index >= 0) {
		_Log("power_daemon: hold %" B_PRId32 " of team %" B_PRId32
			" released\n", token, sender.team);
		fHolds.erase(fHolds.begin() + index);
		return B_OK;
	}
	for (size_t i = 0; i < fHolds.size(); i++) {
		if (fHolds[i].token == token)
			return B_NOT_ALLOWED;
	}
	return B_BAD_VALUE;
}


//! Two teams may use the same number. Called with fLock held.
int32
PowerHolds::_IndexOf(team_id team, int32 token) const
{
	for (size_t i = 0; i < fHolds.size(); i++) {
		if (fHolds[i].team == team && fHolds[i].token == token)
			return (int32)i;
	}
	return -1;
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


/*!	A team that quit or crashed keeps no hold, and neither does a team that
	runs another program now (exec() keeps the team number). Team numbers
	grow and are not reused soon, so a new program never takes over a dead
	team's hold.
*/
std::set<uid_t>
PowerHolds::DropGone()
{
	std::set<uid_t> accounts;
	AutoLocker<BLocker> _(fLock);
	for (size_t i = 0; i < fHolds.size();) {
		BString name;
		if (_ProgramImage(fHolds[i].team, &name) != fHolds[i].image) {
			_Log("power_daemon: hold %" B_PRId32 " dropped, the program "
				"of team %" B_PRId32 " is gone\n", fHolds[i].token,
				fHolds[i].team);
			accounts.insert(fHolds[i].uid);
			fHolds.erase(fHolds.begin() + i);
			continue;
		}
		i++;
	}
	return accounts;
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


/*!	The team's program: its image, and its file name as the Power page
	shows it. -1 when the team has no program image (it is gone).
*/
/*static*/ image_id
PowerHolds::_ProgramImage(team_id team, BString* name)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &info) == B_OK) {
		if (info.type != B_APP_IMAGE)
			continue;
		const char* leaf = strrchr(info.name, '/');
		name->SetTo(leaf != NULL ? leaf + 1 : info.name);
		return info.id;
	}
	return -1;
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


//! At most kLogLinesPerWindow lines a minute. Called with fLock held.
void
PowerHolds::_Log(const char* format, ...)
{
	bigtime_t now = system_time();
	if (now - fLogWindow >= kLogWindow) {
		if (fLogCount > kLogLinesPerWindow) {
			syslog(LOG_INFO, "power_daemon: %" B_PRId32 " hold lines not "
				"logged\n", fLogCount - kLogLinesPerWindow);
		}
		fLogWindow = now;
		fLogCount = 0;
	}
	if (fLogCount++ >= kLogLinesPerWindow)
		return;

	char line[256];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	syslog(LOG_INFO, "%s", line);
}
