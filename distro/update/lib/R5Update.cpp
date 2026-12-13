/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5update.so: the client side of the R5 update service.
 */


#include "R5Update.h"

#include <Message.h>
#include <Messenger.h>
#include <OS.h>

#include <R5Admin.h>
#include <SudoProtocol.h>

#include <string.h>


static status_t
send_request(BMessage& request, BMessage& reply, bigtime_t timeout)
{
	status_t error;
	BMessenger service(R5_UPDATE_SERVICE_SIGNATURE, -1, &error);
	if (error != B_OK || !service.IsValid())
		return B_NAME_NOT_FOUND;

	error = r5_admin_send(service, &request, &reply, timeout);
	if (error != B_OK)
		return error;
	return reply.GetInt32("status", B_ERROR);
}


extern "C" status_t
r5_update_check_now(void)
{
	BMessage request(R5_UPDATE_CHECK_NOW);
	BMessage reply;
	return send_request(request, reply, 5000000);
}


extern "C" status_t
r5_update_get_status(BMessage* status)
{
	if (status == NULL)
		return B_BAD_VALUE;

	BMessage request(R5_UPDATE_GET_STATUS);
	BMessage reply;
	status_t error = send_request(request, reply, 5000000);
	if (error != B_OK)
		return error;

	*status = reply;
	status->what = R5_UPDATE_GET_STATUS;
	status->RemoveName("status");
	return B_OK;
}


static int32
report_started_thread(void*)
{
	// Login can show Sign in before launch_daemon started the service.
	for (int32 attempt = 0; attempt < 60; attempt++) {
		BMessage request(R5_UPDATE_STARTED);
		BMessage reply;
		status_t error = send_request(request, reply, 5000000);
		if (error != B_NAME_NOT_FOUND && error != B_TIMED_OUT
			&& error != B_BAD_PORT_ID) {
			return error;
		}
		snooze(2000000);
	}
	return B_TIMED_OUT;
}


extern "C" void
r5_update_report_started(void)
{
	static int32 sReported = 0;
	if (atomic_or(&sReported, 1) != 0)
		return;

	thread_id thread = spawn_thread(report_started_thread,
		"r5 update started", B_LOW_PRIORITY, NULL);
	if (thread >= 0)
		resume_thread(thread);
}


//	#pragma mark - boot counter


static status_t
send_boot_try(BMessage& request, BMessage& reply)
{
	status_t error = r5_admin_send(BMessenger(kSudoServerSignature),
		&request, &reply, 10000000);
	if (error != B_OK)
		return error;
	return reply.GetInt32("status", B_ERROR);
}


extern "C" status_t
r5_update_get_boot_try(r5_boot_try_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;

	BMessage request(kMsgSudoBootTryRead);
	BMessage reply;
	status_t error = send_boot_try(request, reply);
	if (error != B_OK)
		return error;

	memset(info, 0, sizeof(*info));
	info->mode = reply.GetInt32("mode", 0);
	info->tries_left = reply.GetInt32("tries left", 0);
	info->failed_starts = reply.GetInt32("failed starts", 0);
	strlcpy(info->fallback_state, reply.GetString("fallback state", ""),
		sizeof(info->fallback_state));
	if (info->mode != R5_UPDATE_BOOT_TRY
		&& info->mode != R5_UPDATE_BOOT_FELL_BACK) {
		return B_BAD_DATA;
	}
	return B_OK;
}


extern "C" status_t
r5_update_arm_boot_try(const char* fallbackState)
{
	if (fallbackState == NULL)
		return B_BAD_VALUE;

	BMessage request(kMsgSudoBootTryArm);
	request.AddString("fallback state", fallbackState);
	BMessage reply;
	return send_boot_try(request, reply);
}


extern "C" status_t
r5_update_confirm_boot_try(bool newestStarted)
{
	BMessage request(kMsgSudoBootTryConfirm);
	request.AddBool("newest", newestStarted);
	BMessage reply;
	return send_boot_try(request, reply);
}


//	#pragma mark - Software update page (13 Dec 2026)


extern "C" status_t
r5_update_install(void)
{
	BMessage request(R5_UPDATE_INSTALL);
	BMessage reply;
	return send_request(request, reply, 5000000);
}


extern "C" status_t
r5_update_get_history(BMessage* history)
{
	if (history == NULL)
		return B_BAD_VALUE;

	BMessage request(R5_UPDATE_GET_HISTORY);
	BMessage reply;
	status_t error = send_request(request, reply, 10000000);
	if (error != B_OK)
		return error;

	*history = reply;
	history->what = R5_UPDATE_GET_HISTORY;
	history->RemoveName("status");
	return B_OK;
}


extern "C" status_t
r5_update_go_back(const char* state)
{
	if (state == NULL || strncmp(state, "state_", 6) != 0
		|| strchr(state, '/') != NULL) {
		return B_BAD_VALUE;
	}
	BMessage request(R5_UPDATE_GO_BACK);
	request.AddString("state", state);
	BMessage reply;
	return send_request(request, reply, 5000000);
}


extern "C" status_t
r5_update_set_channel(bool on)
{
	BMessage request(R5_UPDATE_SET_CHANNEL);
	request.AddBool("on", on);
	BMessage reply;
	return send_request(request, reply, 5000000);
}


extern "C" status_t
r5_update_refresh_recovery(void)
{
	BMessage request(R5_UPDATE_REFRESH_RECOVERY);
	BMessage reply;
	return send_request(request, reply, 5000000);
}
