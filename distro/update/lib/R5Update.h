/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5update.so: talks to the R5 update service (update_service, uid 0).
 * Contract: docs/LIBR5.md, "Update service"; design:
 * docs/design/X1-TEST-UPDATER.md.
 *
 * A function that shipped does not change. New ones go at the end.
 */
#ifndef _R5_UPDATE_H
#define _R5_UPDATE_H


#include <SupportDefs.h>


class BMessage;


#define R5_UPDATE_SERVICE_SIGNATURE "application/x-vnd.R5OS-update_service"

// The channel file the service reads. Owned by uid 0, not writable by group
// or others; the service ignores it otherwise.
#define R5_UPDATE_CHANNEL_FILE "/boot/system/settings/r5-update/channel"


// Requests on the service's admin port (r5_admin_send()). Every reply has
// int32 "status".
enum {
	// Fetch the channel now instead of at the next interval. Only a sender
	// that r5_admin_sender_elevated() allows.
	R5_UPDATE_CHECK_NOW		= 'r5uc',
	// The service's state; anyone may ask. Reply fields: see
	// r5_update_get_status().
	R5_UPDATE_GET_STATUS	= 'r5us',
	// This start reached Sign in. Only uid 0 (Login).
	R5_UPDATE_STARTED		= 'r5ug'
};


// The values of the status field "state".
#define R5_UPDATE_STATE_OFF			"off"
	// no channel file, or one the service does not trust
#define R5_UPDATE_STATE_IDLE		"idle"
	// the active build is the channel's build
#define R5_UPDATE_STATE_CHECKING	"checking"
#define R5_UPDATE_STATE_DOWNLOADING	"downloading"
#define R5_UPDATE_STATE_INSTALLING	"installing"
#define R5_UPDATE_STATE_RESTARTING	"restarting"
#define R5_UPDATE_STATE_FAILED		"failed"
	// the last check failed; "error" says why, the next check tries again


#ifdef __cplusplus
extern "C" {
#endif

// Asks the service to check the channel now. B_OK when the check was started;
// B_NOT_ALLOWED without an administrator's Yes; B_NAME_NOT_FOUND when the
// service does not run.
status_t	r5_update_check_now(void);

// The service's state, in "status":
//   string "state"        one of R5_UPDATE_STATE_*
//   string "channel"      the channel URL, absent when there is none
//   bool   "test"         the test channel (logs are sent after each start;
//                          the start is confirmed without waiting for them)
//   int32  "build"        build number of the active channel build, 0 unknown
//   string "build id"     build id of the active channel build
//   string "error"        why the last check failed
//   int64  "last check"   real_time_clock() of the last check, 0 never
//   string "log key"      the fingerprint of this computer's log key (hex)
//   string "start"        how this start went (since 8 Dec 2026): "new" (a
//                         new build), "same", "fallback" (the boot counter
//                         fell back), "old state" (an old package state
//                         chosen in the boot menu), absent before Sign in
//   string "package state" the old package state that runs, absent for the
//                         newest
//   bool   "confirmed"    this start is confirmed (in the test channel: the
//                         logs were sent)
status_t	r5_update_get_status(BMessage* status);

// For Login, when Sign in is on screen. Tells the service once, from a
// thread of its own, so the caller never waits; it tries again for two
// minutes when the service is not running yet.
void		r5_update_report_started(void);


// Added 8 Dec 2026: the boot counter, the firmware variable R5BootTry that
// lets the boot loader fall back to the previous package state when a new
// build does not reach Sign in (docs/BOOT-TRY.md). The three calls go to
// sudo_server, which carries them out for uid 0 only (the update service);
// anyone else gets B_NOT_ALLOWED. B_NOT_SUPPORTED when the firmware's
// variables cannot be reached (a BIOS start, safe mode, a virtual machine
// without UEFI).

#define R5_BOOT_TRY_STATE_NAME_SIZE	64

enum {
	// A new build is on trial: the loader starts the newest package state
	// while "tries_left" is not 0, then falls back.
	R5_UPDATE_BOOT_TRY		= 1,
	// The new build did not reach Sign in: the loader starts
	// "fallback_state" at every start, until a newer build is armed.
	R5_UPDATE_BOOT_FELL_BACK	= 2
};

typedef struct r5_boot_try_info {
	int32	mode;
		// R5_UPDATE_BOOT_TRY or R5_UPDATE_BOOT_FELL_BACK
	int32	tries_left;
	int32	failed_starts;
		// starts since the last confirmed one
	char	fallback_state[R5_BOOT_TRY_STATE_NAME_SIZE];
		// a package state, "state_..." in system/packages/administrative
} r5_boot_try_info;

// The variable. B_ENTRY_NOT_FOUND when there is none (the normal case),
// B_BAD_DATA when there is one the loader would ignore.
status_t	r5_update_get_boot_try(r5_boot_try_info* info);

// Arms a trial before the restart into a new build: start the newest package
// state once, then "fallbackState" (a state name, "state_..."). Replaces a
// variable that is there. B_BAD_VALUE for anything that is not a state name.
status_t	r5_update_arm_boot_try(const char* fallbackState);

// A start reached Sign in. "newestStarted": the newest package state is the
// one running; the variable is then removed. Otherwise a "fell back"
// variable stays (the loader keeps starting that state) with its failed
// starts back at 0, and a "try" variable stays as it is. B_OK when there is
// no variable.
status_t	r5_update_confirm_boot_try(bool newestStarted);

#ifdef __cplusplus
}
#endif


// Added 13 Dec 2026: the Software update page (Settings, About R5), the
// install to another volume and the recovery build (step 4 of
// docs/design/X1-TEST-UPDATER.md). Requests on the service's admin port;
// every reply has int32 "status".
enum {
	// Install the build that is ready (state R5_UPDATE_STATE_READY) and
	// restart. Only a sender that r5_admin_sender_elevated() allows.
	R5_UPDATE_INSTALL			= 'r5ui',
	// The earlier package states; anyone may ask. Reply fields: see
	// r5_update_get_history().
	R5_UPDATE_GET_HISTORY		= 'r5uh',
	// Make the packages of string "state" the newest again and restart.
	// Elevated senders only.
	R5_UPDATE_GO_BACK			= 'r5ub',
	// bool "on": the channel file on or off (R5_UPDATE_CHANNEL_FILE and
	// R5_UPDATE_CHANNEL_OFF_FILE swap names). Elevated senders only.
	R5_UPDATE_SET_CHANNEL		= 'r5uo',
	// Copy the build that runs to the recovery partition; the reply comes
	// when the copy started. Elevated senders only.
	R5_UPDATE_REFRESH_RECOVERY	= 'r5ur'
};

// Where a channel file that was switched off waits (same rules as the
// channel file).
#define R5_UPDATE_CHANNEL_OFF_FILE "/boot/system/settings/r5-update/channel.off"

// Another value of the status field "state": a build of a channel that is
// not the test channel is downloaded and checked, and waits for "Install and
// restart" (R5_UPDATE_INSTALL).
#define R5_UPDATE_STATE_READY		"ready"

// Status fields added 13 Dec 2026 (r5_update_get_status()):
//   string "channel file"   "on" (R5_UPDATE_CHANNEL_FILE is there), "off"
//                           (only R5_UPDATE_CHANNEL_OFF_FILE), "none"
//   bool   "off test"       the switched-off file is a test channel
//   string "off channel"    its URL
//   int32  "ready build"    the build of the last check that differs from
//   string "ready build id" this computer (downloading, ready, installing);
//                           absent when it has nothing new
//   string "package"        one per changed package of that build
//   int64  "package size"   one per changed package, bytes
//   string "recovery"       how the last copy to the recovery partition went
//   int64  "recovery time"  when (real_time_clock()), 0 never


// r5_update_install_offline() flags.
enum {
	// Keep the packages that are replaced in a state folder on the target
	// (system/packages/administrative/state_<date>), as package_daemon
	// does, so the target can start its earlier state. Without the flag
	// they are removed once the new set is active (the recovery partition,
	// which holds one build).
	R5_UPDATE_OFFLINE_KEEP_OLD_STATE	= 0x01,

	// Install the packages that the target does not have too, so that it
	// holds the same set as the caller's list (the recovery partition; 28 Dec
	// 2026). Not for a person's own volume: what is missing there was
	// removed.
	R5_UPDATE_OFFLINE_ADD_MISSING		= 0x02
};


#ifdef __cplusplus
extern "C" {
#endif

// "Install and restart": the service installs the build that is ready and
// restarts. B_OK when it started; B_NOT_ALLOWED without an administrator's
// Yes; B_ENTRY_NOT_FOUND when no build is ready.
status_t	r5_update_install(void);

// The earlier package states of this computer, newest first, in "history":
//   string "state"        the state folder, "state_..." (one per state)
//   int64  "time"         when the change that made it was installed
//                         (the folder's creation time, seconds since 1970)
//   string "packages"     one string per state: the package names that
//                         change put aside, separated by ", "
//   int64  "size"         one per state: their size in bytes
//   string "running"      the state that runs, absent for the newest
status_t	r5_update_get_history(BMessage* history);

// "Go back to before <date>": the service makes the packages of "state"
// (one of r5_update_get_history()) the newest again in one package_daemon
// transaction, keeps what runs now as an earlier state, arms the boot
// counter and restarts. Only packages this computer has now are put back,
// so programs installed later stay. B_NOT_ALLOWED without an administrator's
// Yes; B_BAD_VALUE for an unknown state.
status_t	r5_update_go_back(const char* state);

// The channel file on or off. Off renames it to R5_UPDATE_CHANNEL_OFF_FILE,
// on renames it back; nothing else is written. B_ENTRY_NOT_FOUND when there
// is no file to switch; B_NOT_ALLOWED without an administrator's Yes.
status_t	r5_update_set_channel(bool on);

// Asks the service to copy the build that runs to the recovery partition of
// the disk /boot is on, through r5_update_install_offline(). Only a build
// the service installed from a signed list, while its newest state runs and
// its start is confirmed. B_OK when the copy was started; the status fields
// "recovery" and "recovery time" say how it went (no recovery partition,
// mounted, copied, already there). B_NOT_ALLOWED without an administrator's
// Yes.
status_t	r5_update_refresh_recovery(void);

// Installs package files on another R5 volume that is not running ("offline",
// docs/design/X1-TEST-UPDATER.md section 1): "targetRoot" is that volume's
// mount point, with system/packages on it. Each file of "packages" replaces
// the active package of the same package name there (read from the
// package's own info); a package the target does not have is skipped, unless
// one that is installed requires it and nothing on the target provides it;
// one that is already the same file (size and sha256) is left alone. The
// order is the one package_daemon keeps: the new files go in under names of
// their own, then the old activation file is kept in a new state folder,
// then the new activated-packages file replaces the old one in one rename,
// and only then are the old files moved into the state folder. A failure
// before that rename removes the new files and leaves the target as it was.
// Runs as uid 0; the boot volume is refused (that is package_daemon's).
// "oldState" (may be NULL) gets the state folder's name; empty when nothing
// changed or without R5_UPDATE_OFFLINE_KEEP_OLD_STATE. "_replaced" (may be
// NULL) gets the number of packages replaced or added. B_DEVICE_FULL when the target
// lacks the room.
status_t	r5_update_install_offline(const char* targetRoot,
				const char* const* packages, int32 count, uint32 flags,
				char* oldState, size_t oldStateSize, int32* _replaced);

#ifdef __cplusplus
}
#endif


#endif	// _R5_UPDATE_H
