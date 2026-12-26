/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Private: the messages between libr5power.so, the Power page in Settings
 * and the power service (power_daemon), and the machine settings with their
 * defaults (docs/POWER.md, sections 3 and 7). A code that shipped does not
 * change.
 */
#ifndef _R5_POWER_PROTOCOL_H
#define _R5_POWER_PROTOCOL_H


#include <Message.h>


#define R5_POWER_SERVICE_SIGNATURE	"application/x-vnd.Haiku-powermanagement"
	// Haiku's own power_daemon (BServer signature); its launch job is
	// x-vnd.Haiku-power_daemon
#define R5_POWER_ADMIN_PORT_NAME	"power admin"
#define R5_POWER_SETTINGS_NAME		"power"
	// in B_SYSTEM_SETTINGS_DIRECTORY; driver_settings text

// To the service's normal messenger (no rights needed)
const uint32 kMsgPowerGetSettings	= 'r5pg';
	// reply: the settings fields below
const uint32 kMsgPowerWatch			= 'r5pa';
const uint32 kMsgPowerUnwatch		= 'r5pu';
	// messenger "target": gets kMsgPowerChanged for the profile and the
	// settings

const uint32 kMsgSensorWatch		= 'r5sw';
const uint32 kMsgSensorUnwatch		= 'r5sx';
	// messenger "target": gets kMsgSensorChanged (<SensorRoster.h>) when a
	// GPU starts or stops throttling, or a sensor comes or goes

// To the service's admin port (r5_admin_send(), administrator or grant)
const uint32 kMsgPowerSetSettings	= 'r5ps';
	// the settings fields; reply: int32 "status"

// To the service's admin port, from any program (added 15 Dec 2026,
// docs/design/KEEP-SCREEN-ON.md). The kernel names the team and uid.
const uint32 kMsgPowerHold			= 'r5ph';
	// int32 "flags" (power_hold_flags), string "reason", int32 "token"
	// (since 23 Dec 2026: the sender's own number for the hold, so it can
	// release a hold whose reply it did not wait for; without one the
	// service chooses); reply: int32 "status", int32 "token"
const uint32 kMsgPowerRelease		= 'r5pr';
	// int32 "token"; reply: int32 "status"
const uint32 kMsgPowerGetHolds		= 'r5pl';
	// reply: int32 "status", a BMessage "hold" for each hold of the
	// sender's account (every account for uid 0)

// Sleep (docs/POWER.md, section 6; added 24 Dec 2026), to the admin port,
// administrator or grant; kMsgPowerSleep without "wake after" also from the
// person on screen
const uint32 kMsgPowerSleep			= 'r5pz';
	// int32 "wake after", seconds, 0 for never; reply: int32 "status",
	// string "reason". B_OK: under way, the watchers hear how it ends
const uint32 kMsgPowerAllowSleep	= 'r5py';
	// sleep on again after a wake that failed; reply: int32 "status"

static const bigtime_t kPowerSleepNotice = 5000000;
	// how long all programs together get before a sleep; then the computer
	// sleeps anyway (owner, 24 Dec 2026)

static const size_t kPowerHoldReasonMax = 128;
	// bytes; a longer reason is cut at a character boundary
static const size_t kPowerHoldsPerTeam = 8;
static const size_t kPowerHoldsPerAccount = 16;
	// so one person's programs cannot fill the list for everyone
static const size_t kPowerHoldsMax = 64;

// The power service to itself, through its own looper (r5_admin_mark_local):
// the holds of an account changed. Watchers and input_server are told here,
// never on the admin thread.
const uint32 kMsgPowerHoldsChanged	= 'r5pc';
	// int32 "uid"

// The settings fields; the same names as the lines of the file.
#define R5_POWER_PROFILE_BATTERY	"profile_on_battery"
#define R5_POWER_PROFILE_AC			"profile_on_ac"
	// int32, power_profile
#define R5_POWER_DISPLAY_BATTERY	"display_off_on_battery"
#define R5_POWER_DISPLAY_AC			"display_off_on_ac"
#define R5_POWER_SLEEP_BATTERY		"sleep_on_battery"
#define R5_POWER_SLEEP_AC			"sleep_on_ac"
	// int32, minutes; 0 is never
#define R5_POWER_LID_ACTION			"lid_closed"
	// string: "sleep", "display_off", "nothing"
#define R5_POWER_BUTTON_ACTION		"power_button"
	// string: "sleep", "shutdown", "ask", "nothing"
#define R5_POWER_EXTERNAL_AWAKE		"lid_closed_external_display_awake"
#define R5_POWER_DIM_ON_BATTERY		"dim_on_battery"
#define R5_POWER_WAKE_LID			"wake_lid"
#define R5_POWER_WAKE_KEYBOARD		"wake_keyboard"
#define R5_POWER_WAKE_MOUSE			"wake_mouse"
#define R5_POWER_PASSWORD			"password_after_sleep"
	// bool

// The display-off and sleep choices of the page, in minutes
static const int32 kPowerDisplayChoices[] = { 0, 1, 2, 5, 10, 15, 30 };
static const int32 kPowerSleepChoices[] = { 0, 5, 10, 15, 30, 60 };


/*!	The factory setup (docs/POWER.md, section 7). The lid and the power
	button fall back to what works while sleep does not.
*/
static inline void
power_default_settings(BMessage& settings, bool sleepWorks)
{
	settings.MakeEmpty();
	settings.AddInt32(R5_POWER_PROFILE_BATTERY, 1);
	settings.AddInt32(R5_POWER_PROFILE_AC, 1);
	settings.AddInt32(R5_POWER_DISPLAY_BATTERY, 5);
	settings.AddInt32(R5_POWER_DISPLAY_AC, 10);
	settings.AddInt32(R5_POWER_SLEEP_BATTERY, 15);
	settings.AddInt32(R5_POWER_SLEEP_AC, 30);
	settings.AddString(R5_POWER_LID_ACTION,
		sleepWorks ? "sleep" : "display_off");
	settings.AddString(R5_POWER_BUTTON_ACTION, sleepWorks ? "sleep" : "ask");
	settings.AddBool(R5_POWER_EXTERNAL_AWAKE, true);
	settings.AddBool(R5_POWER_DIM_ON_BATTERY, true);
	settings.AddBool(R5_POWER_WAKE_LID, true);
	settings.AddBool(R5_POWER_WAKE_KEYBOARD, true);
	settings.AddBool(R5_POWER_WAKE_MOUSE, false);
	settings.AddBool(R5_POWER_PASSWORD, true);
}


#endif	// _R5_POWER_PROTOCOL_H
