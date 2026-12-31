/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work. The original is air/OS's power_policy.cpp (commit
 * a4ddc48124a9). R5 keeps its settings file (driver_settings), its profile
 * per power source and its lid handling at start; the rest is R5's
 * (docs/POWER.md, step 2).
 */


#include "power_policy.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <Autolock.h>
#include <driver_settings.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <Server.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <errno.h>
#include <new>
#include <sys/stat.h>

#include <File.h>
#include <List.h>
#include <PowerRoster.h>
#include <Roster.h>
#include <String.h>
#include <syslog.h>

#include <PowerProtocol.h>
#include <RosterPrivate.h>
#include <r5_power_profile.h>
#include <r5_start_calls.h>
#include <r5_sleep_request.h>
#include <syscalls.h>


static const bigtime_t kTickInterval = 5000000;
static const bigtime_t kTickWhileOff = 500000;
	// while the timer turned the display off: notice the first input soon
static const bigtime_t kActiveIdle = 2000000;
	// input less than this long ago turns the display on again
static const char* kACDevice = "/dev/power/acpi_ac/0";
static const char* kLidDevice = "/dev/power/acpi_lid/0";

static BPowerRoster* sRoster = NULL;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The holds (docs/design/KEEP-SCREEN-ON.md)
#include <pwd.h>

#include <InputServerTypes.h>
#include <R5Admin.h>
#include <R5ServerProtocol.h>
#include <ScreenSaverSettings.h>

static const char* const kInputServerSignature
	= "application/x-vnd.Be-input_server";
static const bigtime_t kInputServerTimeout = 500000;
	// the tick waits at most this long for input_server

// "Require password after sleep": Login's lock screen
static const char* const kLoginSignature = "application/x-vnd.Haiku-Login";
static const uint32 kLoginLockAction = 'lokc';
	// kLockAction of LoginApp.h, as Deskbar and screen_blanker send it
static const bigtime_t kLockTimeout = 2000000;
	// the sleep waits at most this long for the lock screen
static const char* const kAppServerSignature
	= "application/x-vnd.Haiku-app_server";
static const bigtime_t kScreensTimeout = 10000000;
	// for all screens off, or on again: a panel takes about a second
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT


static bool
valid_minutes(int32 value, const int32* choices, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		if (choices[i] == value)
			return true;
	}
	return false;
}


static bool
valid_action(const char* value, const char* const* actions)
{
	for (int32 i = 0; actions[i] != NULL; i++) {
		if (strcmp(value, actions[i]) == 0)
			return true;
	}
	return false;
}


static const char* const kLidActions[] = { "sleep", "display_off",
	"nothing", NULL };
static const char* const kButtonActions[] = { "sleep", "shutdown", "ask",
	"nothing", NULL };
static const char* const kProfileFields[] = { R5_POWER_PROFILE_BATTERY,
	R5_POWER_PROFILE_AC, NULL };
static const char* const kDisplayFields[] = { R5_POWER_DISPLAY_BATTERY,
	R5_POWER_DISPLAY_AC, NULL };
static const char* const kSleepFields[] = { R5_POWER_SLEEP_BATTERY,
	R5_POWER_SLEEP_AC, NULL };
static const char* const kBoolFields[] = { R5_POWER_EXTERNAL_AWAKE,
	R5_POWER_DIM_ON_BATTERY, R5_POWER_WAKE_LID, R5_POWER_WAKE_KEYBOARD,
	R5_POWER_WAKE_MOUSE, R5_POWER_PASSWORD, NULL };
// SPDX-SnippetEnd


PowerPolicy::PowerPolicy(BServer* server)
	:
	fServer(server),
	fLock("power policy"),
	fOnAC(true),
	fKnowSource(false),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fKnowLid(false),
	fProfile(-1),
	fDisplayOffByTimer(false),
	fDisplayOffByLid(false),
	fLastHeld(0),
	fInputServerFailed(false),
	fSleep(NULL),
	fLockAfterWake(false)
// SPDX-SnippetEnd
{
	LoadSettings();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*static*/ status_t
PowerPolicy::SettingsPath(BPath& path)
{
	// Machine-wide (owner, 22 Nov 2026), not air/OS's per-user file
	status_t status = find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(R5_POWER_SETTINGS_NAME);
	return status;
}


void
PowerPolicy::Start()
{
	if (sRoster == NULL)
		sRoster = new(std::nothrow) BPowerRoster;

	// Once more: only now it is known whether sleep works, and so what the
	// lid and the button do when the file does not say it.
	LoadSettings();

	bool known;
	{
		BAutolock _(fLock);
		known = fKnowSource;
	}
	// A computer without an AC device (a desktop) never hears from the AC
	// monitor: its profile is the plugged-in one.
	if (!known)
		SetOnAC(sRoster != NULL ? sRoster->IsOnAC() : true);
}


bool
PowerPolicy::_SleepWorks()
{
	return sRoster != NULL && sRoster->CanSleep();
}
// SPDX-SnippetEnd


/*!	The settings file has lines like "profile_on_battery 1",
	"display_off_on_ac 10" and "lid_closed display_off" (docs/POWER.md,
	section 3; the names are in PowerProtocol.h). A line that is missing or
	wrong keeps its default. A changed file applies to the current power
	source at once.
*/
void
PowerPolicy::LoadSettings()
{
	BAutolock _(fLock);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BMessage settings;
	power_default_settings(settings, _SleepWorks());

	BPath path;
	void* handle = SettingsPath(path) == B_OK
		? load_driver_settings(path.Path()) : NULL;
	if (handle != NULL) {
		for (int32 i = 0; kProfileFields[i] != NULL; i++) {
			const char* value = get_driver_parameter(handle,
				kProfileFields[i], NULL, NULL);
			if (value != NULL && atoi(value) >= 0
				&& atoi(value) < R5_POWER_PROFILE_COUNT)
				settings.ReplaceInt32(kProfileFields[i], atoi(value));
		}
		for (int32 i = 0; kDisplayFields[i] != NULL; i++) {
			const char* value = get_driver_parameter(handle,
				kDisplayFields[i], NULL, NULL);
			if (value != NULL && valid_minutes(atoi(value),
					kPowerDisplayChoices, B_COUNT_OF(kPowerDisplayChoices)))
				settings.ReplaceInt32(kDisplayFields[i], atoi(value));
		}
		for (int32 i = 0; kSleepFields[i] != NULL; i++) {
			const char* value = get_driver_parameter(handle,
				kSleepFields[i], NULL, NULL);
			if (value != NULL && valid_minutes(atoi(value),
					kPowerSleepChoices, B_COUNT_OF(kPowerSleepChoices)))
				settings.ReplaceInt32(kSleepFields[i], atoi(value));
		}
		const char* value = get_driver_parameter(handle,
			R5_POWER_LID_ACTION, NULL, NULL);
		if (value != NULL && valid_action(value, kLidActions))
			settings.ReplaceString(R5_POWER_LID_ACTION, value);
		value = get_driver_parameter(handle, R5_POWER_BUTTON_ACTION, NULL,
			NULL);
		if (value != NULL && valid_action(value, kButtonActions))
			settings.ReplaceString(R5_POWER_BUTTON_ACTION, value);
		for (int32 i = 0; kBoolFields[i] != NULL; i++) {
			bool defaultValue = settings.GetBool(kBoolFields[i], false);
			settings.ReplaceBool(kBoolFields[i],
				get_driver_boolean_parameter(handle, kBoolFields[i],
					defaultValue, defaultValue));
		}
		unload_driver_settings(handle);
	}
	fSettings = settings;
// SPDX-SnippetEnd

	if (fKnowSource)
		_ApplyProfile();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
PowerPolicy::GetSettings(BMessage& settings)
{
	BAutolock _(fLock);
	settings = fSettings;
}


/*!	An admin request from the Power page (the sender was checked). Every
	field that is there must be valid, or nothing changes. "Sleep" is only
	taken while sleep works on this computer.
*/
status_t
PowerPolicy::SetSettings(const BMessage& request)
{
	BAutolock _(fLock);
	BMessage settings(fSettings);
	bool sleepWorks = _SleepWorks();

	int32 number;
	for (int32 i = 0; kProfileFields[i] != NULL; i++) {
		if (request.FindInt32(kProfileFields[i], &number) != B_OK)
			continue;
		if (number < 0 || number >= R5_POWER_PROFILE_COUNT)
			return B_BAD_VALUE;
		settings.ReplaceInt32(kProfileFields[i], number);
	}
	for (int32 i = 0; kDisplayFields[i] != NULL; i++) {
		if (request.FindInt32(kDisplayFields[i], &number) != B_OK)
			continue;
		if (!valid_minutes(number, kPowerDisplayChoices,
				B_COUNT_OF(kPowerDisplayChoices)))
			return B_BAD_VALUE;
		settings.ReplaceInt32(kDisplayFields[i], number);
	}
	for (int32 i = 0; kSleepFields[i] != NULL; i++) {
		if (request.FindInt32(kSleepFields[i], &number) != B_OK)
			continue;
		if (!valid_minutes(number, kPowerSleepChoices,
				B_COUNT_OF(kPowerSleepChoices)))
			return B_BAD_VALUE;
		settings.ReplaceInt32(kSleepFields[i], number);
	}
	const char* value;
	if (request.FindString(R5_POWER_LID_ACTION, &value) == B_OK) {
		if (!valid_action(value, kLidActions)
			|| (!sleepWorks && strcmp(value, "sleep") == 0))
			return B_BAD_VALUE;
		settings.ReplaceString(R5_POWER_LID_ACTION, value);
	}
	if (request.FindString(R5_POWER_BUTTON_ACTION, &value) == B_OK) {
		if (!valid_action(value, kButtonActions)
			|| (!sleepWorks && strcmp(value, "sleep") == 0))
			return B_BAD_VALUE;
		settings.ReplaceString(R5_POWER_BUTTON_ACTION, value);
	}
	bool flag;
	for (int32 i = 0; kBoolFields[i] != NULL; i++) {
		if (request.FindBool(kBoolFields[i], &flag) == B_OK)
			settings.ReplaceBool(kBoolFields[i], flag);
	}

	status_t status = _Write(settings);
	if (status != B_OK)
		return status;

	fSettings = settings;
	syslog(LOG_INFO, "power_daemon: settings changed\n");
	_Broadcast(B_POWER_SETTINGS_CHANGED);
	if (fKnowSource)
		_ApplyProfile();
	return B_OK;
}


/*!	Writes the file next to the old one and renames it over it, so a
	reader never sees half a file.
*/
status_t
PowerPolicy::_Write(const BMessage& settings)
{
	BPath path;
	status_t status = SettingsPath(path);
	if (status != B_OK)
		return status;

	BString text("# R5 power settings (docs/POWER.md). Written by the power\n"
		"# service; change them on the Power page in Settings.\n");
	for (int32 i = 0; kProfileFields[i] != NULL; i++) {
		text << kProfileFields[i] << " "
			<< settings.GetInt32(kProfileFields[i], 1) << "\n";
	}
	for (int32 i = 0; kDisplayFields[i] != NULL; i++) {
		text << kDisplayFields[i] << " "
			<< settings.GetInt32(kDisplayFields[i], 0) << "\n";
	}
	for (int32 i = 0; kSleepFields[i] != NULL; i++) {
		text << kSleepFields[i] << " "
			<< settings.GetInt32(kSleepFields[i], 0) << "\n";
	}
	text << R5_POWER_LID_ACTION << " "
		<< settings.GetString(R5_POWER_LID_ACTION, "display_off") << "\n";
	text << R5_POWER_BUTTON_ACTION << " "
		<< settings.GetString(R5_POWER_BUTTON_ACTION, "ask") << "\n";
	for (int32 i = 0; kBoolFields[i] != NULL; i++) {
		text << kBoolFields[i] << " "
			<< (settings.GetBool(kBoolFields[i], false) ? "true" : "false")
			<< "\n";
	}

	BString temporary(path.Path());
	temporary << ".new";
	BFile file(temporary.String(), B_WRITE_ONLY | B_CREATE_FILE
		| B_ERASE_FILE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	ssize_t written = file.Write(text.String(), text.Length());
	if (written != text.Length()) {
		unlink(temporary.String());
		return written < 0 ? (status_t)written : B_IO_ERROR;
	}
	file.Sync();
	file.Unset();
	chmod(temporary.String(), 0644);
	if (rename(temporary.String(), path.Path()) != 0) {
		status = errno;
		unlink(temporary.String());
		return status;
	}
	return B_OK;
}
// SPDX-SnippetEnd


void
PowerPolicy::SetOnAC(bool onAC)
{
	BAutolock _(fLock);

	bool changed = !fKnowSource || onAC != fOnAC;
	fOnAC = onAC;
	fKnowSource = true;
	if (!changed)
		return;

	printf("power_daemon: on %s\n", onAC ? "AC" : "battery");
	_ApplyProfile();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// air/OS dims the display here; in R5 that is step 3 (docs/POWER.md).
	// Somebody is there, and the other time limit counts now.
	fDecision.Used(system_time());
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The lid opened or closed. What closing it does is in sleep_decision.h; the
	idea to leave a computer on that starts with its lid closed is air/OS's.
*/
void
PowerPolicy::SetLidOpen(bool open)
{
	bool clamshell;
	{
		BAutolock _(fLock);
		if (!fKnowLid) {
			fKnowLid = true;
			fDecision.SetLid(!open);
			if (!open)
				syslog(LOG_INFO, "power_daemon: lid closed at start\n");
			return;
		}
		if (open == !fDecision.LidClosed())
			return;
		clamshell = fSettings.GetBool(R5_POWER_EXTERNAL_AWAKE, true);
	}

	syslog(LOG_INFO, "power_daemon: lid %s\n", open ? "opened" : "closed");
	if (open) {
		bool wasOff;
		{
			BAutolock _(fLock);
			fDecision.OpenLid();
			wasOff = fDisplayOffByLid;
			fDisplayOffByLid = false;
		}
		if (wasOff)
			_TurnDisplayOn();
		return;
	}

	sleep_facts facts = {};
	facts.now = system_time();
	facts.externalDisplay = clamshell && _HasExternalDisplay();
	sleep_step step;
	{
		BAutolock _(fLock);
		facts.sleepWorks = _SleepWorks();
		facts.lid = _LidAction();
		step = fDecision.CloseLid(facts);
	}
	if (facts.externalDisplay) {
		syslog(LOG_INFO, "power_daemon: lid closed on an external display, "
			"staying awake\n");
	}
	if (step == kStepSleep && _Sleep(kSleepLid) != B_OK)
		step = kStepDisplayOff;
	if (step == kStepDisplayOff)
		_LidDisplayOff();
}


//! Called with fLock held.
lid_action
PowerPolicy::_LidAction()
{
	const char* value = fSettings.GetString(R5_POWER_LID_ACTION,
		"display_off");
	if (strcmp(value, "nothing") == 0)
		return kLidNothing;
	return strcmp(value, "sleep") == 0 && _SleepWorks()
		? kLidSleep : kLidDisplayOff;
}


void
PowerPolicy::_LidDisplayOff()
{
	{
		BAutolock _(fLock);
		if (!fDecision.LidClosed())
			return;
				// it opened meanwhile
		fDisplayOffByLid = true;
		fDecision.LidTurnedOff();
	}
	_SetDisplay(false);
}


/*!	After a wake: the lid may have opened while nobody listened. */
void
PowerPolicy::_ReadLid()
{
	int fd = open(kLidDevice, O_RDONLY);
	if (fd < 0)
		return;
	uint8 status;
	ssize_t bytes = read(fd, &status, 1);
	close(fd);
	if (bytes == 1)
		SetLidOpen(status != 0);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
PowerPolicy::PowerButtonPressed()
{
	BString action;
	{
		BAutolock _(fLock);
		if (!fDecision.IsPress(system_time()))
			return;
				// the press that woke the computer, or a second one
		action = fSettings.GetString(R5_POWER_BUTTON_ACTION, "ask");
	}
	// Until sleep works (docs/POWER.md, step 4), "sleep" asks.
	if (action == "sleep" && !_SleepWorks())
		action = "ask";

	syslog(LOG_INFO, "power_daemon: power button, %s\n", action.String());
	if (action == "nothing")
		return;
	if (action == "sleep") {
		_Sleep(kSleepAsked);
		return;
	}
	// Nobody has to see the screen for this one; the graphics driver counts it when
	// the computer has just started.
	if (action != "ask")
		r5_start_tell(R5_START_POWER_BUTTON, 0, 0, 0);

	BRoster roster;
	BRoster::Private rosterPrivate(roster);
	rosterPrivate.ShutDown(false, action == "ask", false);
}


//! The button or the key with the moon, on computers that have one.
void
PowerPolicy::SleepButtonPressed()
{
	{
		BAutolock _(fLock);
		if (!fDecision.IsPress(system_time()))
			return;
	}
	if (_SleepWorks())
		_Sleep(kSleepAsked);
}


bigtime_t
PowerPolicy::TickInterval()
{
	BAutolock _(fLock);
	return fDisplayOffByTimer ? kTickWhileOff : kTickInterval;
}


/*!	The display-off timeout ("Turn off the display after"): the display
	goes off when nobody used the keyboard or the mouse for that long, and
	on again with the next input. The power source is read again, too.
*/
void
PowerPolicy::Tick()
{
	int fd = open(kACDevice, O_RDONLY);
	if (fd >= 0) {
		uint8 status;
		if (read(fd, &status, 1) == 1)
			SetOnAC(status != 0);
		close(fd);
	} else if (sRoster != NULL)
		SetOnAC(sRoster->IsOnAC());

	// A program that quit, crashed or ran exec() holds nothing. input_server
	// hears the accounts that hold the screen on again on every tick: it
	// forgets them after kInputServerStale (it may have restarted, or a
	// message may have been lost).
	std::set<uid_t> dropped = fHolds.DropGone();
	for (std::set<uid_t>::const_iterator it = dropped.begin();
			it != dropped.end(); ++it) {
		BAutolock _(fLock);
		_BroadcastHolds(*it);
	}
	_TellInputServer(true);

	bigtime_t idle;
	int32 screens;
	if (_AskScreens(NULL, idle, screens) != B_OK)
		return;
	bool turnOn = false;
	bool turnOff = false;
	bool held = _DisplayHeld();
	{
		BAutolock _(fLock);
		// A display hold of the person on screen stops the display-off
		// timer, which starts again when the hold ends. It does not turn
		// a display that is already off on again: only input does (owner,
		// 15 Dec 2026, docs/design/KEEP-SCREEN-ON.md). B_HOLD_SYSTEM_AWAKE
		// is for the sleep timer, which comes with docs/POWER.md step 4.
		bigtime_t now = system_time();
		if (held)
			fLastHeld = now;
		bigtime_t heldIdle = idle;
		if (fLastHeld > 0 && now - fLastHeld < heldIdle)
			heldIdle = now - fLastHeld;
		int32 minutes = fSettings.GetInt32(
			fOnAC ? R5_POWER_DISPLAY_AC : R5_POWER_DISPLAY_BATTERY, 0);
		if (fDisplayOffByTimer) {
			if (idle < kActiveIdle) {
				fDisplayOffByTimer = false;
				turnOn = !fDisplayOffByLid;
			}
		} else if (minutes > 0 && !fDisplayOffByLid
			&& heldIdle >= (bigtime_t)minutes * 60000000LL) {
			fDisplayOffByTimer = true;
			turnOff = true;
		}
	}
	if (turnOff) {
		syslog(LOG_INFO, "power_daemon: idle, turning the display off\n");
		_SetDisplay(false);
	} else if (turnOn)
		_TurnDisplayOn();

	_SleepTick(idle);
	_TellPerson(idle);
}


/*!	"Put the computer to sleep after", and a lid that waits for the external
	display (sleep_decision.h).
*/
void
PowerPolicy::_SleepTick(bigtime_t idle)
{
	sleep_facts facts = {};
	facts.now = system_time();
	facts.idle = idle;
	facts.sleepWorks = _SleepWorks();
	facts.held = facts.sleepWorks && _SleepHeld();

	bool needsDisplays;
	{
		BAutolock _(fLock);
		facts.minutes = fSettings.GetInt32(
			fOnAC ? R5_POWER_SLEEP_AC : R5_POWER_SLEEP_BATTERY, 0);
		facts.lid = _LidAction();
		needsDisplays = fDecision.NeedsDisplays()
			&& fSettings.GetBool(R5_POWER_EXTERNAL_AWAKE, true);
	}
	if (needsDisplays)
		facts.externalDisplay = _HasExternalDisplay();

	sleep_cause cause = kSleepAsked;
	sleep_step step;
	bool heldBack;
	{
		BAutolock _(fLock);
		step = fDecision.Tick(facts, &cause);
		heldBack = fDecision.HeldBack(facts);
		if (step == kStepDisplayOn) {
			fDisplayOffByLid = false;
			fDisplayOffByTimer = false;
			fLastHeld = facts.now;
				// the display's time starts again, too
		}
	}
	if (heldBack) {
		syslog(LOG_INFO, "power_daemon: nobody uses the computer, but a "
			"program keeps it awake\n");
	}
	if (step == kStepSleep && _Sleep(cause) != B_OK && cause == kSleepLid)
		step = kStepDisplayOff;
	if (step == kStepDisplayOff)
		_LidDisplayOff();
	else if (step == kStepDisplayOn) {
		syslog(LOG_INFO, "power_daemon: an external display was connected with "
			"the lid closed\n");
		_TurnDisplayOn();
	}
}


status_t
PowerPolicy::_Sleep(sleep_cause cause)
{
	BString reason;
	return _Sleep(cause, 0, reason);
}


/*!	Not with fLock held. An error: the computer stays awake, and "reason", the
	syslog (PowerSleep::Start()) and a notification say why.
*/
status_t
PowerPolicy::_Sleep(sleep_cause cause, uint32 wakeAfter, BString& reason)
{
	if (fSleep == NULL)
		return B_NO_INIT;
	static const char* const kCauses[] = { "asked for", "nobody uses the "
		"computer", "the lid is closed" };
	syslog(LOG_INFO, "power_daemon: going to sleep: %s\n", kCauses[cause]);
	{
		// Before the start: the end may come at once.
		BAutolock _(fLock);
		fDecision.Started(system_time());
	}
	status_t status = fSleep->Start(cause, wakeAfter, reason);
	if (status != B_OK && !fSleep->IsBusy()) {
		// Nothing is under way, so DidWake() does not come.
		{
			BAutolock _(fLock);
			fDecision.Ended(system_time(), false, _LidAction());
		}
		_NoteRefusal(cause, status, reason.String());
	}
	return status;
}


/*!	The person hears why the computer stayed awake, whatever the cause of the
	sleep was (owner, 25 Dec 2026). Not with fLock held.
*/
void
PowerPolicy::_NoteRefusal(sleep_cause cause, status_t status,
	const char* reason)
{
	// Somebody touched the computer or opened the lid, or it shuts down:
	// nobody waits for the sleep any more.
	if (status == B_CANCELED || status == B_SHUTTING_DOWN || !_SleepWorks())
		return;
	{
		BAutolock _(fLock);
		fNotice.Refused(cause, system_time());
		fNoticeReason = reason;
	}
	if (cause == kSleepAsked)
		_TellPerson(0);
			// the others wait for the next tick, and for somebody to come
}


/*!	What the person on screen has to know: that the computer stayed awake, and
	that sleep is off after a wake that failed. Their own Deskbar shows it, in
	their language; on Sign in and behind the lock it waits. Not with fLock held.
*/
void
PowerPolicy::_TellPerson(bigtime_t idle)
{
	bool wakeFailed = sRoster != NULL && sRoster->WakeFailed();
	{
		BAutolock _(fLock);
		if (!wakeFailed && !fNotice.IsPending())
			return;
	}
	uid_t uid;
	if (!_AccountOnScreen(uid))
		return;

	BString offReason;
	if (wakeFailed)
		PowerSleep::GetOffReason(offReason);

	BAutolock _(fLock);
	if (wakeFailed && fToldSleepOff.count(uid) == 0) {
		BMessage message(kMsgPowerChanged);
		message.AddInt32("change", B_POWER_SLEEP_OFF);
		message.AddString("reason", offReason);
		if (_SendToAccount(uid, message) > 0)
			fToldSleepOff.insert(uid);
	}
	if (fNotice.IsDue(system_time(), idle, fDecision.LidClosed())) {
		BMessage message(kMsgPowerChanged);
		message.AddInt32("change", B_POWER_SLEEP_REFUSED);
		message.AddString("reason", fNoticeReason);
		if (_SendToAccount(uid, message) > 0)
			fNotice.Clear();
	}
}


bool
PowerPolicy::MayAskForSleep(uid_t uid)
{
	uid_t shown;
	return _SleepWorks() && _AccountOnScreen(shown) && shown == uid;
}


status_t
PowerPolicy::RequestSleep(uint32 wakeAfter, BString& reason)
{
	return _Sleep(kSleepAsked, wakeAfter, reason);
}


void
PowerPolicy::SleepAllowed()
{
	BAutolock _(fLock);
	fToldSleepOff.clear();
	_Broadcast(B_POWER_SETTINGS_CHANGED);
		// the Power page takes its line away
}


void
PowerPolicy::SetSleep(PowerSleep* sleep)
{
	fSleep = sleep;
}


/*!	Whether something keeps the computer awake. B_HOLD_SYSTEM_AWAKE counts for
	every account, also on Sign in and behind the lock (owner, 25 Dec 2026): a
	copy of somebody who locked the screen or switched to another person goes on,
	and so do an update and sound that plays (the mixer runs in
	media_addon_server). A hold is gone with its program, so with a log out, too.
	A hold that keeps the screen on, a film, counts while that person is on
	screen.
*/
bool
PowerPolicy::_SleepHeld()
{
	if (!fHolds.Accounts(B_HOLD_SYSTEM_AWAKE).empty())
		return true;
	uid_t uid;
	return _AccountOnScreen(uid) && fHolds.Holds(uid, B_HOLD_DISPLAY_ON);
}


/*!	From the admin thread: it only changes the list and posts a message to
	the service's looper, which tells the watchers and input_server
	(HoldsChanged()). So a program that takes a hold gets its answer at once.
*/
status_t
PowerPolicy::AddHold(const r5_admin_sender& sender, uint32 flags,
	const char* reason, int32* _token)
{
	status_t status = fHolds.Add(sender, flags, reason, _token);
	if (status == B_OK)
		_PostHoldsChanged(sender.uid);
	return status;
}


status_t
PowerPolicy::ReleaseHold(const r5_admin_sender& sender, int32 token)
{
	status_t status = fHolds.Remove(sender, token);
	if (status == B_OK)
		_PostHoldsChanged(sender.uid);
	return status;
}


void
PowerPolicy::GetHolds(const r5_admin_sender& sender, BMessage* reply)
{
	fHolds.Get(sender, reply);
}


//! On the service's looper, from kMsgPowerHoldsChanged. Not with fLock held.
void
PowerPolicy::HoldsChanged(uid_t uid)
{
	{
		BAutolock _(fLock);
		_BroadcastHolds(uid);
	}
	_TellInputServer(false);
}


void
PowerPolicy::_PostHoldsChanged(uid_t uid)
{
	BMessage message(kMsgPowerHoldsChanged);
	message.AddInt32("uid", (int32)uid);
	if (r5_admin_mark_local(&message) != B_OK)
		return;
	fServer->PostMessage(&message);
		// lost when the queue is full; the next tick tells input_server
}


//! A display hold of the account whose desktop is shown. None on Sign in,
//! the lock screen, or while switching (Login clears the session file).
bool
PowerPolicy::_DisplayHeld()
{
	uid_t uid;
	return !fHolds.Accounts(B_HOLD_DISPLAY_ON).empty()
		&& _AccountOnScreen(uid) && fHolds.Holds(uid, B_HOLD_DISPLAY_ON);
}


bool
PowerPolicy::_AccountOnScreen(uid_t& uid)
{
	BString login;
	if (r5_admin_active_session(login) != B_OK)
		return false;
	struct passwd entry;
	struct passwd* found = NULL;
	char buffer[1024];
	if (getpwnam_r(login.String(), &entry, buffer, sizeof(buffer), &found)
			!= 0 || found == NULL)
		return false;
	uid = found->pw_uid;
	return true;
}


/*!	Tells input_server which accounts hold the screen on, so its screen
	saver filter waits while one of them is on screen. input_server decides
	who is on screen itself. On the looper only. "everyTick": from Tick(),
	sent while a hold exists, because input_server forgets the list after
	kInputServerStale; otherwise sent only when the list of accounts
	changed. Each message has a serial that grows, so input_server never
	takes an older list after a newer one. Not with fLock held.
*/
void
PowerPolicy::_TellInputServer(bool everyTick)
{
	std::set<uid_t> accounts = fHolds.Accounts(B_HOLD_DISPLAY_ON);
	{
		BAutolock _(fLock);
		bool changed = accounts != fToldInputServer;
		if (!changed && (!everyTick || accounts.empty()))
			return;
		fToldInputServer = accounts;
	}

	BMessenger inputServer(kInputServerSignature);
	if (!inputServer.IsValid())
		return;
	BMessage request(IS_R5_SET_SCREEN_SAVER_HOLD);
	request.AddInt64("serial", system_time());
	for (std::set<uid_t>::const_iterator it = accounts.begin();
			it != accounts.end(); ++it) {
		request.AddInt32("uid", (int32)*it);
	}
	BMessage reply;
	status_t status = r5_admin_send(inputServer, &request, &reply,
		kInputServerTimeout);
	if (status == B_OK && reply.GetInt32("status", B_ERROR) == B_OK)
		fInputServerFailed = false;
	if (status == B_OK)
		status = reply.GetInt32("status", B_ERROR);
	if (status != B_OK) {
		// Sent again on the next tick; logged once until it works again.
		if (!fInputServerFailed) {
			syslog(LOG_INFO, "power_daemon: input_server did not take the "
				"screen saver holds: %s\n", strerror(status));
		}
		fInputServerFailed = true;
		BAutolock _(fLock);
		fToldInputServer.clear();
		fToldInputServer.insert((uid_t)-1);
	}
}


void
PowerPolicy::AddWatcher(const BMessenger& target)
{
	// Any program may watch, so the list has a limit: per team and in all
	// (root services audit R19). A watcher that is gone is dropped when a
	// change is sent.
	static const size_t kMaxWatchersPerTeam = 8;
	static const size_t kMaxWatchers = 64;
	if (!target.IsValid())
		return;
	BAutolock _(fLock);
	size_t sameTeam = 0;
	for (size_t i = 0; i < fWatchers.size(); i++) {
		if (fWatchers[i] == target)
			return;
		if (fWatchers[i].Team() == target.Team())
			sameTeam++;
	}
	if (sameTeam >= kMaxWatchersPerTeam || fWatchers.size() >= kMaxWatchers)
		return;
	fWatchers.push_back(target);
}


void
PowerPolicy::RemoveWatcher(const BMessenger& target)
{
	BAutolock _(fLock);
	for (size_t i = 0; i < fWatchers.size(); i++) {
		if (fWatchers[i] == target) {
			fWatchers.erase(fWatchers.begin() + i);
			return;
		}
	}
}


/*!	B_POWER_HOLDS_CHANGED only to the watchers of account "uid" and of
	uid 0: another account's Power page does not show these holds and need
	not ask. Called with fLock held. A watcher that is gone is dropped.
*/
void
PowerPolicy::_BroadcastHolds(uid_t uid)
{
	BMessage message(kMsgPowerChanged);
	message.AddInt32("change", B_POWER_HOLDS_CHANGED);
	_SendToAccount(uid, message);
	if (uid != 0)
		_SendToAccount(0, message);
}


/*!	Only to the watchers of account "uid". Returns how many got it. Called with
	fLock held. A watcher that is gone is dropped.
*/
int32
PowerPolicy::_SendToAccount(uid_t uid, const BMessage& _message)
{
	BMessage message(_message);
	int32 count = 0;
	for (size_t i = 0; i < fWatchers.size();) {
		team_info info;
		if (get_team_info(fWatchers[i].Team(), &info) != B_OK) {
			fWatchers.erase(fWatchers.begin() + i);
			continue;
		}
		if (info.uid == uid) {
			status_t status = fWatchers[i].SendMessage(&message,
				(BHandler*)NULL, 100000);
			if (status == B_BAD_PORT_ID) {
				fWatchers.erase(fWatchers.begin() + i);
				continue;
			}
			if (status == B_OK)
				count++;
		}
		i++;
	}
	return count;
}


// Called with fLock held.
void
PowerPolicy::_Broadcast(int32 change, int32 profile)
{
	BMessage message(kMsgPowerChanged);
	message.AddInt32("change", change);
	if (profile >= 0)
		message.AddInt32("profile", profile);
	_BroadcastMessage(message);
}


// Called with fLock held. A watcher that is gone is dropped.
void
PowerPolicy::_BroadcastMessage(const BMessage& _message)
{
	BMessage message(_message);
	for (size_t i = 0; i < fWatchers.size();) {
		if (fWatchers[i].SendMessage(&message, (BHandler*)NULL, 100000)
				== B_BAD_PORT_ID) {
			fWatchers.erase(fWatchers.begin() + i);
			continue;
		}
		i++;
	}
}


void
PowerPolicy::GetSleepWatchers(std::vector<BMessenger>& watchers)
{
	BAutolock _(fLock);
	watchers = fWatchers;
}


//! On the sleep's thread, as the next one.
bool
PowerPolicy::SleepStillWanted(sleep_cause cause)
{
	bigtime_t idle;
	int32 screens;
	if (_AskScreens(NULL, idle, screens) != B_OK)
		idle = 0;
	BAutolock _(fLock);
	return fDecision.StillWanted(cause, system_time(), idle);
}


/*!	On the sleep's thread. The lock screen comes before the sleep, so that the
	desktop is not on screen after the wake, not even for a moment.
*/
void
PowerPolicy::AboutToSleep()
{
	bool ask;
	{
		BAutolock _(fLock);
		ask = fSettings.GetBool(R5_POWER_PASSWORD, true);
	}
	bool locked = !ask || _LockScreen();
	BAutolock _(fLock);
	fLockAfterWake = !locked;
}


/*!	On the sleep's thread. app_server has the driver of the screens
	(AS_R5_SLEEP_SCREENS, R5ServerProtocol.h).
*/
status_t
PowerPolicy::SleepScreens(bool sleep)
{
	BMessenger server(kAppServerSignature);
	if (!sleep && !server.IsValid()) {
		// At the start of the computer it may come after this service. Its
		// screens are on then.
		return B_NO_INIT;
	}
	BMessage request(AS_R5_SLEEP_SCREENS);
	request.AddBool("sleep", sleep);
	BMessage reply;
	status_t status = r5_admin_send(server, &request, &reply,
		kScreensTimeout);
	if (status == B_OK)
		status = (status_t)reply.what;
	if (status != B_OK && status != B_NOT_SUPPORTED) {
		syslog(LOG_ERR, "power_daemon: turning the screens %s: %s\n",
			sleep ? "off" : "on", strerror(status));
	}
	return status;
}


/*!	The check boxes under Wake on the Power page. */
uint32
PowerPolicy::WakeSources()
{
	BAutolock _(fLock);
	uint32 sources = 0;
	if (fSettings.GetBool(R5_POWER_WAKE_LID, true))
		sources |= R5_WAKE_LID;
	if (fSettings.GetBool(R5_POWER_WAKE_KEYBOARD, true))
		sources |= R5_WAKE_KEYBOARD;
	if (fSettings.GetBool(R5_POWER_WAKE_MOUSE, false))
		sources |= R5_WAKE_POINTER;
	return sources;
}


/*!	Asks Login for its lock screen and waits until it is there. True when it is,
	and when there is nobody to lock out: on Sign in, and for the guest account,
	which has no password. Not with fLock held.
*/
bool
PowerPolicy::_LockScreen()
{
	uid_t uid;
	if (!_AccountOnScreen(uid) || r5_admin_is_system_guest(uid))
		return true;

	const bigtime_t end = system_time() + kLockTimeout;
	BMessage request(kLoginLockAction);
	BMessage reply;
	status_t status = r5_admin_send(BMessenger(kLoginSignature), &request,
		&reply, kLockTimeout);
	if (status == B_OK)
		status = reply.GetInt32("error", B_ERROR);
	// Login answers first and then locks. It clears the account on screen when
	// app_server shows the other desktop.
	uid_t shown;
	while (status == B_OK && _AccountOnScreen(shown)) {
		if (system_time() >= end)
			status = B_TIMED_OUT;
		else
			snooze(20000);
	}
	if (status != B_OK) {
		syslog(LOG_ERR, "power_daemon: the screen is not locked for the "
			"sleep: %s\n", strerror(status));
		return false;
	}

	// A screen saver that locks asks Login once more when it ends, so after the
	// password the person would have to type it again. Told that the computer
	// shuts down, it ends without that.
	BList teams;
	be_roster->GetAppList(SCREEN_BLANKER_SIG, &teams);
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id team = (team_id)(addr_t)teams.ItemAt(i);
		team_info info;
		if (get_team_info(team, &info) != B_OK || info.uid != uid)
			continue;
		BMessage quit(B_QUIT_REQUESTED);
		quit.AddBool("_shutdown_", true);
		BMessenger(NULL, team).SendMessage(&quit, (BHandler*)NULL, 100000);
	}
	return true;
}


void
PowerPolicy::DidWake(const BMessage& message, sleep_cause cause)
{
	status_t status = message.GetInt32("status", B_ERROR);
	bool slept = status == B_OK;
	bool lidClosed;
	bool wasOff;
	bool lockNow;
	{
		BAutolock _(fLock);
		lockNow = slept && fLockAfterWake;
		fLockAfterWake = false;
		if (slept)
			fNotice.Clear();
	}
	if (lockNow)
		_LockScreen();
	{
		BAutolock _(fLock);
		fDecision.Ended(system_time(), slept, _LidAction());
		if (slept)
			fLastHeld = system_time();
				// the display's time starts again, too
		_BroadcastMessage(message);
	}
	if (slept)
		_ReadLid();
	else
		_NoteRefusal(cause, status, message.GetString("reason", ""));
	{
		BAutolock _(fLock);
		lidClosed = fDecision.LidClosed();
		if (slept && !lidClosed) {
			// The lid or the power button woke it: that is no input, which
			// would turn on a display that was off before the sleep.
			fDisplayOffByTimer = false;
			fDisplayOffByLid = false;
		}
		wasOff = fDisplayOffByTimer || fDisplayOffByLid;
	}
	if (slept && !lidClosed)
		_TurnDisplayOn();
	else if (!slept && lidClosed && cause == kSleepLid)
		_LidDisplayOff();
	else if (wasOff) {
		// SleepScreens() turned them on again.
		_SetDisplay(false);
	}
}
// SPDX-SnippetEnd


void
PowerPolicy::_ApplyProfile()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// docs/POWER.md, section 4: the profile syscall sets the scheduler mode
	// and the cpufreq module's profile. Called with fLock held.
	int32 profile = fSettings.GetInt32(
		fOnAC ? R5_POWER_PROFILE_AC : R5_POWER_PROFILE_BATTERY,
		R5_POWER_PROFILE_BALANCED);
	if (profile == fProfile)
		return;

	status_t status = _kern_r5_set_power_profile(profile);
	if (status != B_OK) {
		syslog(LOG_ERR, "power_daemon: setting profile %" B_PRId32
			" failed: %s\n", profile, strerror(status));
		return;
	}
	syslog(LOG_INFO, "power_daemon: profile %" B_PRId32 " (%s)\n", profile,
		fOnAC ? "plugged in" : "on battery");
	fProfile = profile;
	_Broadcast(B_POWER_PROFILE_CHANGED, profile);
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*!	What app_server knows of the person at the computer, and with "on" the
	display on or off first. Not through a desktop of this service's own
	(BScreen, idle_time()): it got the one of Sign in, which is hidden once
	somebody signs in. The display then never went off, and the time without use
	counted from the sign-in (#6163). Not with fLock held.
*/
status_t
PowerPolicy::_AskScreens(const bool* on, bigtime_t& _idle, int32& _screens)
{
	BMessenger server(kAppServerSignature);
	if (!server.IsValid())
		return B_NO_INIT;
	BMessage request(AS_R5_SCREENS_IN_USE);
	if (on != NULL)
		request.AddBool("on", *on);
	BMessage reply;
	status_t status = r5_admin_send(server, &request, &reply, kScreensTimeout);
	if (status == B_OK)
		status = (status_t)reply.what;
	_idle = reply.GetInt64("idle", 0);
	_screens = reply.GetInt32("screens", 0);
	return status;
}


/*!	Whether a second screen shows the desktop. R5's app_server has no call
	that tells the built-in panel from an external display (air/OS added
	one), so this counts the screens: with only one, there is no telling,
	and the lid action applies.
*/
bool
PowerPolicy::_HasExternalDisplay()
{
	bigtime_t idle;
	int32 screens;
	return _AskScreens(NULL, idle, screens) == B_OK && screens > 1;
}


status_t
PowerPolicy::_SetDisplay(bool on)
{
	bigtime_t idle;
	int32 screens;
	status_t status = _AskScreens(&on, idle, screens);
	if (status != B_OK) {
		syslog(LOG_INFO, "power_daemon: turning the display %s failed: %s\n",
			on ? "on" : "off", strerror(status));
	}
	return status;
}


/*!	When the display does not come on, the next input tries it again (Tick()).
	Not where it cannot be turned off either.
*/
void
PowerPolicy::_TurnDisplayOn()
{
	status_t status = _SetDisplay(true);
	if (status == B_OK || status == B_UNSUPPORTED || status == B_NO_INIT)
		return;
	BAutolock _(fLock);
	fDisplayOffByTimer = true;
}
// SPDX-SnippetEnd
