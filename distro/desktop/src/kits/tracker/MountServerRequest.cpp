/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "MountServerRequest.h"

#include <new>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>

#include <Autolock.h>
#include <Locker.h>
#include <Message.h>
#include <String.h>

#include <MountServer.h>
#include <R5Admin.h>


namespace BPrivate {


struct async_request {
	BMessage	request;
	BString		reason;
	BMessenger	replyTo;
};


// One request after the other, so that settings changed one after the
// other arrive in that order.
static BLocker sAsyncLock("mount server requests");


status_t
send_mount_server_request(BMessage* request, const BMessenger* replyTo,
	BMessage* reply, bigtime_t timeout)
{
	if (request == NULL)
		return B_BAD_VALUE;

	request->RemoveName("reply to");
	if (replyTo != NULL && replyTo->IsValid())
		request->AddMessenger("reply to", *replyTo);

	BMessage localReply;
	if (reply == NULL)
		reply = &localReply;

	status_t status = r5_admin_send(BMessenger(kMountServerSignature),
		request, reply, timeout);
	if (status == B_OK)
		status = reply->GetInt32("error", B_OK);
	return status;
}


static status_t
async_request_thread(void* data)
{
	async_request* job = static_cast<async_request*>(data);

	BAutolock locker(sAsyncLock);
	const BMessenger* replyTo = job->replyTo.IsValid() ? &job->replyTo : NULL;
	BMessage reply;
	status_t status = send_mount_server_request(&job->request, replyTo,
		&reply);
	if (status == B_NOT_ALLOWED && !job->reason.IsEmpty()) {
		BAdminKit::BAdminRequest elevation(job->reason.String());
		if (elevation.Go() == B_OK) {
			reply.MakeEmpty();
			status = send_mount_server_request(&job->request, replyTo,
				&reply);
		}
	}
	if (status != B_OK) {
		syslog(LOG_NOTICE, "Tracker: the mount server did not take request "
			"'%.4s': %s", (const char*)&job->request.what, strerror(status));
	}

	if (replyTo != NULL) {
		if (status == B_OK && job->request.what == kGetNetworkShares)
			replyTo->SendMessage(&reply);
		else if (status != B_OK) {
			BMessage failed(kNetworkShareReply);
			failed.AddInt32("request", job->request.what);
			failed.AddInt32("error", status);
			int32 id;
			if (job->request.FindInt32("id", &id) == B_OK)
				failed.AddInt32("id", id);
			replyTo->SendMessage(&failed);
		}
	}

	delete job;
	return status;
}


status_t
send_mount_server_request_async(const BMessage& request, const char* reason,
	const BMessenger* replyTo)
{
	async_request* job = new(std::nothrow) async_request;
	if (job == NULL)
		return B_NO_MEMORY;
	job->request = request;
	job->reason = reason;
	if (replyTo != NULL)
		job->replyTo = *replyTo;

	thread_id thread = spawn_thread(&async_request_thread,
		"mount server request", B_NORMAL_PRIORITY, job);
	if (thread < 0) {
		delete job;
		return thread;
	}
	return resume_thread(thread);
}


}	// namespace BPrivate
