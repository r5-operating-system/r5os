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


#endif	// _R5_UPDATE_H
