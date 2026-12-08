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
