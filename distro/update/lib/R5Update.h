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
//   bool   "test"         the test channel (logs are sent after each start)
//   int32  "build"        build number of the active channel build, 0 unknown
//   string "build id"     build id of the active channel build
//   string "error"        why the last check failed
//   int64  "last check"   real_time_clock() of the last check, 0 never
//   string "log key"      the fingerprint of this computer's log key (hex)
status_t	r5_update_get_status(BMessage* status);

// For Login, when Sign in is on screen. Tells the service once, from a
// thread of its own, so the caller never waits; it tries again for two
// minutes when the service is not running yet.
void		r5_update_report_started(void);

#ifdef __cplusplus
}
#endif


#endif	// _R5_UPDATE_H
