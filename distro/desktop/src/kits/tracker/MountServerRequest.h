/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _MOUNT_SERVER_REQUEST_H
#define _MOUNT_SERVER_REQUEST_H


#include <Messenger.h>
#include <SupportDefs.h>


class BMessage;


namespace BPrivate {


// Since 9 Dec 2026 the mount server takes mounting, unmounting, its settings
// and the network shares only on its admin port, where the kernel names who
// asks (MountServer.h, root services audit R11).

// Sends "request" there and waits for the answer that it was taken. With
// "replyTo", what the server answers when the work is done (a
// kNetworkShareReply) goes there. "reply", if given, gets the answer (the
// shares, for kGetNetworkShares). Returns the error of sending, or the
// answer's "error".
status_t	send_mount_server_request(BMessage* request,
				const BMessenger* replyTo = NULL, BMessage* reply = NULL,
				bigtime_t timeout = 5000000);

// The same in a thread of its own, so that no window waits. With "reason",
// for a request that may need an administrator (mount all, the settings, a
// disk that is not the person's own): when the server says B_NOT_ALLOWED,
// the administrator prompt asks with "reason" (BAdminKit::BAdminRequest),
// and after a Yes the request is sent once more. With "replyTo", the
// shares (kGetNetworkShares) go there, and so does a kNetworkShareReply with
// the "request", its "id" and the "error" when the server did not take the
// request; the answer when the work is done goes there anyway. Requests sent
// this way go out one after the other.
status_t	send_mount_server_request_async(const BMessage& request,
				const char* reason = NULL, const BMessenger* replyTo = NULL);


}	// namespace BPrivate


using BPrivate::send_mount_server_request;
using BPrivate::send_mount_server_request_async;


#endif	// _MOUNT_SERVER_REQUEST_H
