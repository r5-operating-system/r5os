/*
 * Copyright 2007-2009 Oliver Ruiz Dorantes, oliver.ruiz.dorantes_at_gmail.com
 * Copyright 2008 Mika Lindqvist, monni1995_at_gmail.com
 * All rights reserved. Distributed under the terms of the MIT License.
 */

#include <stdio.h>
#include <sys/socket.h>

#include <String.h>

#include <bluetooth/L2CAP/btL2CAP.h>

#include "Debug.h"
#include "SDPServer.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <errno.h>
#include <poll.h>
#include <sys/time.h>
#include <string.h>
#include <syslog.h>

#include "SDPRecords.h"
// SPDX-SnippetEnd


SDPServer::SDPServer()
	:
	fThreadID(-1),
	fServerSocket(-1),
	fClientSocket(-1),
	fIsShuttingDown(false)
{
}


SDPServer::~SDPServer()
{
	Stop();
}


status_t
SDPServer::Start()
{
	if (fThreadID > 0) {
		// Already running
		return B_OK;
	}

	fIsShuttingDown = false;

	// Spawn the SDP thread
	fThreadID = spawn_thread(_ListenThread, "SDP server thread", B_NORMAL_PRIORITY, this);
	if (fThreadID < 0) {
		TRACE_BT("SDP: Failed launching the SDP server thread\n");
		return fThreadID;
	}

	return resume_thread(fThreadID);
}


void
SDPServer::Stop()
{
	if (fThreadID > 0) {
		fIsShuttingDown = true;

		// Close the socket to unblock the accept() call
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// 0 is a valid descriptor.
		if (fServerSocket >= 0) {
		// SPDX-SnippetEnd
			close(fServerSocket);
			fServerSocket = -1;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Unblock an active client recv() immediately so shutdown does not
		// sit for the 30 s idle timeout.
		int32 client = atomic_get_and_set(&fClientSocket, -1);
		if (client >= 0)
			shutdown(client, SHUT_RDWR);
		// SPDX-SnippetEnd

		status_t threadReturnStatus;
		wait_for_thread(fThreadID, &threadReturnStatus);
		TRACE_BT("SDP: Server thread exited with: %s\n", strerror(threadReturnStatus));

		fThreadID = -1;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*static*/ void
SDPServer::_LogRequest(const uint8* request, size_t requestSize,
	const uint8* answer, size_t answerSize)
{
	// The PDU, the UUIDs it searches for and the answer: no address, and
	// SDP carries no key material.
	char uuids[64] = "";
	if (requestSize >= 5 && (request[0] == r5sdp::kServiceSearchRequest
			|| request[0] == r5sdp::kServiceSearchAttributeRequest)) {
		r5sdp::Reader reader = { request + 5, requestSize - 5, 0 };
		uint32_t pattern[r5sdp::kMaxPatternUUIDs];
		int count = 0;
		if (r5sdp::read_pattern(reader, pattern, &count)) {
			size_t used = 0;
			for (int i = 0; i < count && used < sizeof(uuids); i++) {
				int written = snprintf(uuids + used, sizeof(uuids) - used,
					" %#" B_PRIx32, (uint32)pattern[i]);
				if (written < 0)
					break;
				used += written;
			}
		} else
			strlcpy(uuids, " (unreadable pattern)", sizeof(uuids));
	}
	syslog(LOG_INFO, "bluetooth_server: sdp server: request pdu %#x, %"
		B_PRIuSIZE " bytes%s%s; answer pdu %#x, %" B_PRIuSIZE " bytes",
		requestSize > 0 ? request[0] : 0, requestSize,
		uuids[0] != '\0' ? ", uuids" : "", uuids,
		answerSize > 0 ? answer[0] : 0, answerSize);
}
// SPDX-SnippetEnd


int32
SDPServer::_ListenThread(void* data)
{
	SDPServer* server = (SDPServer*)data;
	return server->_Run();
}


int32
SDPServer::_Run()
{
	// Set up the SDP socket
	struct sockaddr_l2cap loc_addr = {0};
	status_t status;
	char buffer[512] = "";

	TRACE_BT("SDP: SDP server thread up...\n");

	fServerSocket = socket(PF_BLUETOOTH, SOCK_SEQPACKET, BLUETOOTH_PROTO_L2CAP);

	if (fServerSocket < 0) {
		TRACE_BT("SDP: Could not create server socket ...\n");
		return B_ERROR;
	}

	// bind socket to port 0x1001 of the first available
	// bluetooth adapter
	loc_addr.l2cap_family = AF_BLUETOOTH;
	loc_addr.l2cap_bdaddr = BDADDR_ANY;
	loc_addr.l2cap_psm = B_HOST_TO_LENDIAN_INT16(1);
	loc_addr.l2cap_len = sizeof(struct sockaddr_l2cap);

	status = bind(fServerSocket, (struct sockaddr*)&loc_addr, sizeof(struct sockaddr_l2cap));

	if (status < 0) {
		TRACE_BT("SDP: Could not bind server socket (%s)...\n", strerror(status));
		close(fServerSocket);
		fServerSocket = -1;
		return status;
	}

	// Listen for up to 10 connections
	status = listen(fServerSocket, 10);

	if (status != B_OK) {
		TRACE_BT("SDP: Could not listen server socket (%s)...\n", strerror(status));
		close(fServerSocket);
		fServerSocket = -1;
		return status;
	}

	while (!fIsShuttingDown) {

		TRACE_BT("SDP: Waiting connection for socket...\n");

		uint len = sizeof(struct sockaddr_l2cap);
		int client = accept(fServerSocket, (struct sockaddr*)&loc_addr, &len);

		// Check if we woke up because of shutdown
		if (fIsShuttingDown) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			if (client >= 0)
				close(client);
			// SPDX-SnippetEnd
			break;
		}

		if (client < 0) {
			TRACE_BT("SDP: Error accepting connection\n");
			continue;
		}

		TRACE_BT("SDP: Incoming connection... %d\n", client);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Every request is answered (SDPRecords.h): the A2DP source and
		// AVRCP records, an empty list for anything else, an error for a
		// broken request. The old loop read 29 bytes at a time and never
		// answered, so a headset that looks first waited until its timeout
		// (docs/BLUETOOTH.md, step 5). The other side closes the channel;
		// a silent one is dropped after 30 s.
		atomic_set(&fClientSocket, client);
		struct timeval timeout = { 1, 0 };
		setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout,
			sizeof(timeout));
		ssize_t receivedSize;
		uint8 request[672];	// the default L2CAP MTU
		uint8 answer[672];
		bigtime_t idleDeadline = system_time() + 30000000LL;
		// What a device asks and what it gets, and how the channel ends,
		// without its address: a DualSense opened only this channel on a
		// reconnect and no HID channel (#5550).
		int requests = 0;
		const char* ended = "shutdown";
		syslog(LOG_INFO, "bluetooth_server: sdp server: a device opened a "
			"channel");
		while (!fIsShuttingDown) {
			struct pollfd pfd;
			pfd.fd = client;
			pfd.events = POLLIN;
			pfd.revents = 0;
			int ready = poll(&pfd, 1, 500);
			if (fIsShuttingDown)
				break;
			if (ready == 0) {
				if (system_time() >= idleDeadline) {
					ended = "idle for 30 s";
					break;
				}
				continue;
			}
			if (ready < 0) {
				ended = "poll failed";
				break;
			}
			receivedSize = recv(client, request, sizeof(request), 0);
			if (receivedSize <= 0) {
				ended = receivedSize == 0 ? "closed by the device"
					: strerror(errno);
				break;
			}
			idleDeadline = system_time() + 30000000LL;
			size_t length = r5sdp::HandleRequest(request, receivedSize,
				answer, sizeof(answer));
			_LogRequest(request, receivedSize, answer, length);
			requests++;
			if (length > 0 && send(client, answer, length, 0) < 0) {
				ended = "send failed";
				break;
			}
		}
		syslog(LOG_INFO, "bluetooth_server: sdp server: channel ended (%s) "
			"after %d request%s", ended, requests, requests == 1 ? "" : "s");
		atomic_set(&fClientSocket, -1);
		(void)buffer;
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Every accepted connection used to leak its descriptor.
		close(client);
		if (fIsShuttingDown)
			break;
		// SPDX-SnippetEnd

		snooze(50000);
		TRACE_BT("SDP: Waiting for next connection...\n");
	}

	return B_NO_ERROR;
}
