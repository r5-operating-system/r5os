/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_ADMIN_WIRE_H
#define _R5_ADMIN_WIRE_H


/*!	The wire format of an admin request (docs/LIBR5.md, "Admin requests"),
	header-only and private. libr5admin.so (r5_admin_send(), the admin port)
	and libbe.so (_control_input_server_(), which cannot link libr5admin)
	both include it, so there is one definition of the format and of the
	client's checks. Everything here is static inline: no symbol is
	exported, and libbe's ABI does not change.

	A client asks the service's normal messenger for its admin port
	(R5_ADMIN_PORT_REQUEST), checks that the port belongs to the service's
	team, and writes the flattened request there with code
	kR5AdminRequestCode and the reply port in kR5AdminReplyPortField. The
	service reads it with the kernel-named sender and answers on that port
	with kR5AdminReplyCode.
*/


#include <Message.h>
#include <Messenger.h>
#include <OS.h>

#include <stdlib.h>
#include <string.h>
#include <unistd.h>


// Sent to a service's normal messenger: the answer has int32 "port", the
// service's admin port. The same value as R5_ADMIN_PORT_REQUEST (R5Admin.h).
static const uint32 kR5AdminPortRequest = 'r5AP';
static const int32 kR5AdminRequestCode = 'r5AR';
static const int32 kR5AdminReplyCode = 'r5AA';
#define kR5AdminReplyPortField "r5:reply port"
// Larger requests are refused: an admin request is a few fields.
static const ssize_t kR5AdminMaxRequest = 64 * 1024;

// Wipes what a request left in a message before it is freed (libr5admin
// passes its own; libbe has none and passes NULL).
typedef void (*r5_admin_wire_wipe_hook)(BMessage& message);


static inline void
r5_admin_wire_wipe(void* data, size_t size)
{
	volatile uint8* p = static_cast<volatile uint8*>(data);
	for (size_t i = 0; i < size; i++)
		p[i] = 0;
}


/*!	The admin port of \a service, which must belong to the service's team.
	Since 8 Dec 2026 (installer audit M2) a caller that is not uid 0 talks
	only to a uid 0 team: a program could register a service's signature
	while the service is not running, and receive the next request.
*/
static inline status_t
r5_admin_wire_find_port(const BMessenger& service, bigtime_t timeout,
	port_id* _port)
{
	if (!service.IsValid())
		return B_BAD_PORT_ID;

	BMessage portRequest(kR5AdminPortRequest);
	BMessage portReply;
	status_t status = service.SendMessage(&portRequest, &portReply, timeout,
		timeout);
	if (status != B_OK)
		return status;
	port_id port = portReply.GetInt32("port", -1);
	port_info info;
	if (port < 0 || get_port_info(port, &info) != B_OK
		|| info.team != service.Team())
		return B_BAD_PORT_ID;
	if (geteuid() != 0) {
		team_info serviceTeam;
		if (get_team_info(service.Team(), &serviceTeam) != B_OK
			|| serviceTeam.uid != 0)
			return B_NOT_ALLOWED;
	}
	*_port = port;
	return B_OK;
}


/*!	The same port, found in the list of the service team's own ports by its
	\a name, for a caller that must not wait for the service's looper. No
	message is sent. Only for a service whose admin port has a fixed name.
*/
static inline status_t
r5_admin_wire_find_port_by_name(const BMessenger& service, const char* name,
	port_id* _port)
{
	if (!service.IsValid())
		return B_BAD_PORT_ID;
	if (geteuid() != 0) {
		team_info serviceTeam;
		if (get_team_info(service.Team(), &serviceTeam) != B_OK
			|| serviceTeam.uid != 0)
			return B_NOT_ALLOWED;
	}
	port_info info;
	int32 cookie = 0;
	while (get_next_port_info(service.Team(), &cookie, &info) == B_OK) {
		if (strcmp(info.name, name) == 0) {
			*_port = info.port;
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


/*!	Sends \a request to the admin \a port of \a serviceTeam and waits up to
	\a timeout for the reply. The port is checked again: it must still
	belong to that team. \a _sent tells whether the request is in the port:
	when only the reply is late, the service still carries it out.
*/
static inline status_t
r5_admin_wire_call(port_id port, team_id serviceTeam, BMessage* request,
	BMessage* reply, bigtime_t timeout, r5_admin_wire_wipe_hook wipeMessage,
	bool* _sent = NULL)
{
	if (_sent != NULL)
		*_sent = false;
	if (request == NULL || reply == NULL)
		return B_BAD_VALUE;
	port_info info;
	if (port < 0 || get_port_info(port, &info) != B_OK
		|| info.team != serviceTeam)
		return B_BAD_PORT_ID;

	port_id replyPort = create_port(1, "r5 admin reply");
	if (replyPort < 0)
		return replyPort;

	BMessage copy(*request);
	copy.RemoveName(kR5AdminReplyPortField);
	copy.AddInt32(kR5AdminReplyPortField, replyPort);
	ssize_t size = copy.FlattenedSize();
	char* buffer = size > 0 && size <= kR5AdminMaxRequest
		? (char*)malloc(size) : NULL;
	if (buffer == NULL) {
		if (wipeMessage != NULL)
			wipeMessage(copy);
		delete_port(replyPort);
		return size > kR5AdminMaxRequest ? B_BAD_VALUE : B_NO_MEMORY;
	}
	status_t status = copy.Flatten(buffer, size);
	if (status == B_OK) {
		status = write_port_etc(port, kR5AdminRequestCode, buffer, size,
			B_RELATIVE_TIMEOUT, timeout);
	}
	// The request may hold a password or derived key: wipe before freeing,
	// the flattened buffer and the copy alike.
	r5_admin_wire_wipe(buffer, size);
	free(buffer);
	if (wipeMessage != NULL)
		wipeMessage(copy);
	if (status != B_OK) {
		delete_port(replyPort);
		return status;
	}
	if (_sent != NULL)
		*_sent = true;

	ssize_t replySize = port_buffer_size_etc(replyPort, B_RELATIVE_TIMEOUT,
		timeout);
	if (replySize < 0) {
		delete_port(replyPort);
		return replySize;
	}
	char* replyBuffer = (char*)malloc(replySize > 0 ? replySize : 1);
	if (replyBuffer == NULL) {
		delete_port(replyPort);
		return B_NO_MEMORY;
	}
	int32 code;
	ssize_t bytesRead = read_port_etc(replyPort, &code, replyBuffer, replySize,
		B_RELATIVE_TIMEOUT, 0);
	delete_port(replyPort);
	if (bytesRead < 0) {
		r5_admin_wire_wipe(replyBuffer, replySize);
		free(replyBuffer);
		return bytesRead;
	}
	status = code == kR5AdminReplyCode ? reply->Unflatten(replyBuffer, bytesRead)
		: B_ERROR;
	// Audit P21: the reply may carry a secret; wiped before it is freed.
	r5_admin_wire_wipe(replyBuffer, replySize);
	free(replyBuffer);
	return status;
}


/*!	Writes \a request to the admin port without a reply port and does not
	wait for an answer: for a notice the service only takes in (app_server's
	screen layout, the input-method replicant's registration), sent from a
	thread that must not wait on the service (Haiku sent these with
	BMessenger::SendMessage() and no reply). The service still reads the
	kernel-named sender; requests on one port are read in order. \a timeout
	is only for a full port.
*/
static inline status_t
r5_admin_wire_post(port_id port, team_id serviceTeam, const BMessage* request,
	bigtime_t timeout)
{
	if (request == NULL)
		return B_BAD_VALUE;
	port_info info;
	if (port < 0 || get_port_info(port, &info) != B_OK
		|| info.team != serviceTeam)
		return B_BAD_PORT_ID;

	BMessage copy(*request);
	copy.RemoveName(kR5AdminReplyPortField);
	ssize_t size = copy.FlattenedSize();
	char* buffer = size > 0 && size <= kR5AdminMaxRequest
		? (char*)malloc(size) : NULL;
	if (buffer == NULL)
		return size > kR5AdminMaxRequest ? B_BAD_VALUE : B_NO_MEMORY;
	status_t status = copy.Flatten(buffer, size);
	if (status == B_OK) {
		status = write_port_etc(port, kR5AdminRequestCode, buffer, size,
			B_RELATIVE_TIMEOUT, timeout);
	}
	r5_admin_wire_wipe(buffer, size);
	free(buffer);
	return status;
}


#endif	// _R5_ADMIN_WIRE_H
