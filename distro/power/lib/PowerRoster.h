/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The R5 Power Kit, libr5power.so (docs/POWER.md, section 3; docs/LIBR5.md,
 * "Power Kit"; R5Book power-kit.html). Next to libbe, never part of it.
 *
 * A function that shipped does not change. New ones go at the end.
 */
#ifndef _R5_POWER_ROSTER_H
#define _R5_POWER_ROSTER_H


#include <Messenger.h>
#include <PowerHold.h>
#include <R5Chassis.h>
#include <SupportDefs.h>


class BMessage;
class BString;


// The one message a watching program gets. Its int32 "change" says what
// changed; for a battery change the program reads GetBatteryInfo() again.
const uint32 kMsgPowerChanged = 'r5pw';

enum power_change {
	B_POWER_BATTERY_CHANGED		= 1,
		// charge, state or time left of a battery; a battery came or went
	B_POWER_AC_CHANGED			= 2,
		// plugged in or unplugged; bool "on ac"
	B_POWER_PROFILE_CHANGED		= 3,
		// int32 "profile"
	B_POWER_SETTINGS_CHANGED	= 4,
		// the machine's power settings were changed
	B_POWER_WILL_SLEEP			= 5,
		// sent since 24 Dec 2026: the computer goes to sleep. Save what must
		// not be lost and close connections before MessageReceived()
		// returns. It waits for all programs together at most 5 seconds,
		// and a program cannot refuse. To go on after MessageReceived(),
		// keep the message with DetachCurrentMessage() and delete it when
		// you are done
	B_POWER_DID_WAKE			= 6,
		// follows every B_POWER_WILL_SLEEP: int32 "status", B_OK after a
		// sleep; otherwise the computer stayed awake, string "reason".
		// After a sleep "reason" is only there when a device did not come
		// back, and names it
	B_POWER_HOLDS_CHANGED		= 7,
		// added 15 Dec 2026: a program took or dropped a hold
		// (BPowerKit::BPowerHold); read GetHolds() again
	B_POWER_SLEEP_REFUSED		= 8,
		// added 25 Dec 2026, for the programs of the person on screen, when
		// that person is there to read it: the computer should have gone to
		// sleep and stayed awake. string "reason", in English. Deskbar shows
		// it as a notification
	B_POWER_SLEEP_OFF			= 9
		// added 25 Dec 2026, once for each person on screen: the computer did
		// not wake up the last time, so sleep is off until AllowSleep().
		// "reason" as with B_POWER_SLEEP_REFUSED. Deskbar shows this one, too
};

enum power_profile {
	B_POWER_PROFILE_SAVER		= 0,
	B_POWER_PROFILE_BALANCED	= 1,
	B_POWER_PROFILE_PERFORMANCE	= 2
};

enum power_battery_state {
	B_POWER_BATTERY_DISCHARGING	= 0x01,
	B_POWER_BATTERY_CHARGING	= 0x02,
	B_POWER_BATTERY_CRITICAL	= 0x04,
	B_POWER_BATTERY_NOT_CHARGING = 0x08
		// plugged in, and the firmware holds the charge where it is
};

enum power_sleep_state {
	B_POWER_SLEEP_NONE			= 0,
		// the firmware offers no sleep state
	B_POWER_SLEEP_S0IX			= 1,
		// suspend to idle (Modern Standby)
	B_POWER_SLEEP_S3			= 2
		// suspend to RAM
};

struct power_battery_info {
	uint32		state;
		// power_battery_state flags
	int32		percent;
		// charge, 0 to 100; -1 when unknown
	bigtime_t	time_left;
		// seconds until empty (discharging) or full (charging); -1 when
		// unknown
	int32		health;
		// full charge capacity in percent of the design capacity; -1 when
		// the firmware does not report both
	int32		capacity;
	int32		full_capacity;
	int32		design_capacity;
		// in mWh, or in mAh when "in_mah" is true
	bool		in_mah;
	int32		rate;
		// how fast it empties or fills now, in mW, or in mA when "in_mah" is
		// true; -1 when unknown. Added 30 Dec 2026, in a reserved field
	uint32		_reserved[7];
};


// Added 25 Dec 2026, for BPowerRoster::WakeSources()
enum power_wake_source {
	B_POWER_WAKE_LID		= 1 << 0,
	B_POWER_WAKE_KEYBOARD	= 1 << 1,
	B_POWER_WAKE_POINTER	= 1 << 2
		// a mouse, a touchpad or a pointing stick
};


class BPowerRoster {
public:
								BPowerRoster();
								~BPowerRoster();

	// Reading needs no rights and works in Safe mode.
			int32				CountBatteries() const;
			status_t			GetBatteryInfo(int32 index,
									power_battery_info* info) const;
			bool				IsOnAC() const;
				// true without a battery, or with one that is not
				// discharging
			power_profile		Profile() const;
			bool				CanChangeProfile() const;
				// false when the processor offers no speed control: the
				// profile menus are gray
			bool				CanSleep(
									power_sleep_state* state = NULL) const;
				// true when this computer goes to sleep by itself and with
				// the lid and the power button; "state" is the state the
				// firmware offers

	// The machine's power settings, from the power service. Reading needs
	// no rights. Changing them is an admin request (libr5admin.so): the
	// service checks the sender and writes the file. B_NO_INIT when the
	// service is not running (Safe mode).
			status_t			GetSettings(BMessage* settings) const;
			status_t			SetSettings(const BMessage& settings);

	// Changes reach the target as kMsgPowerChanged. A program never polls.
	static	status_t			StartWatching(BMessenger target);
	static	status_t			StopWatching(BMessenger target);

	// Added 15 Dec 2026 (docs/design/KEEP-SCREEN-ON.md). The holds that
	// keep the screen on or the computer awake, of the caller's own
	// account (uid 0: every account), one BMessage "hold" each: string
	// "name" (the program), string "reason", int32 "flags"
	// (power_hold_flags), int32 "team", int32 "uid". B_NO_INIT without
	// the power service.
			status_t			GetHolds(BMessage* holds) const;

	// Added 24 Dec 2026 (docs/POWER.md, section 6). An admin request, like
	// SetSettings(). Since 25 Dec 2026 the person on screen may also ask for
	// a sleep without "wakeAfter", when CanSleep() is true.
	// Sleep() returns before the computer sleeps: B_OK when it is under
	// way, and the watchers get B_POWER_DID_WAKE when it is over. Any
	// other result: it stays awake, and "reason" says why, in English.
	// "wakeAfter" is in seconds, 0 for never.
			status_t			Sleep(uint32 wakeAfter = 0,
									BString* reason = NULL);
			status_t			AllowSleep();
				// after a wake that failed, sleep is off until this; the
				// watchers get B_POWER_SETTINGS_CHANGED

	// Added 25 Dec 2026. Needs no rights.
			bool				WakeFailed() const;
				// true from a start after a wake that failed until
				// AllowSleep()
			uint32				WakeSources() const;
				// power_wake_source flags: what this computer can let
				// wake it, and leave out

private:
								BPowerRoster(const BPowerRoster&);
			BPowerRoster&		operator=(const BPowerRoster&);

			void*				fData;
			uint32				_reserved[8];
};


namespace BPowerKit {

/*!	A hold (docs/design/KEEP-SCREEN-ON.md, added 15 Dec 2026), kept as long
	as the object lives, like a BAutolock. Dropped by the destructor, or by
	the power service when the team quits or crashes. The flags and the C
	calls under it are in <PowerHold.h>.
*/
class BPowerHold {
public:
								BPowerHold(uint32 flags, const char* reason);
									// reason: one short line the person
									// sees on the Power page
	virtual						~BPowerHold();

			status_t			InitCheck() const;
									// B_OK; B_NO_INIT without the power
									// service (Safe mode); B_BAD_VALUE;
									// B_BUSY over a limit
			uint32				Flags() const;

private:
								BPowerHold(const BPowerHold&);
			BPowerHold&			operator=(const BPowerHold&);

	virtual	void				_ReservedPowerHold1();
	virtual	void				_ReservedPowerHold2();
	virtual	void				_ReservedPowerHold3();
	virtual	void				_ReservedPowerHold4();

			int32				fToken;
			uint32				fFlags;
			status_t			fStatus;
			uint32				_reserved[4];
};

}	// namespace BPowerKit


#endif	// _R5_POWER_ROSTER_H
