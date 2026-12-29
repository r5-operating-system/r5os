/*
 * Copyright 2008, Oliver Ruiz Dorantes. All rights reserved.
 * Copyright 2024, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#include "L2capEndpoint.h"

#include <stdio.h>
#include <string.h>

#include <Errors.h>
#include <NetBufferUtilities.h>

#include "L2capEndpointManager.h"
#include "SupportDefs.h"
#include "l2cap_signal.h"
#include <btDebug.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5BluetoothLE.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "l2cap_peer.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The connection's address, copied under its lock: AddConnection() fills it
// in when Connection Complete comes, which can be after the device's first
// L2CAP request (early ACL data). A torn copy failed safe ("not paired"),
// but it is read whole now.
static bdaddr_t
l2cap_connection_destination(HciConnection* connection)
{
	MutexLocker locker(&connection->fLock);
	return connection->destination;
}
// SPDX-SnippetEnd


static l2cap_qos sDefaultQOS = {
	.flags = 0x0,
	.service_type = 1,
	.token_rate = 0xffffffff, /* maximum */
	.token_bucket_size = 0xffffffff, /* maximum */
	.peak_bandwidth = 0x00000000, /* maximum */
	.access_latency = 0xffffffff, /* don't care */
	.delay_variation = 0xffffffff /* don't care */
};


static inline status_t
posix_error(status_t error)
{
	if (error == B_TIMED_OUT)
		return B_WOULD_BLOCK;

	return error;
}


// #pragma mark - endpoint


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// From air/OS 23a9cfe4f1 by jmgasper. Signaling timeouts (Core 6.0, Vol 3,
// Part A, 6.2): how long a request may go unanswered, and how long a peer
// may keep a connection pending once it said so. Without them connect() and
// close() on a channel whose peer went quiet waited for the socket's own
// timeout, which SDP's connect() and every close() do not set: for ever.
static const bigtime_t kResponseTimeout = 20000000;
static const bigtime_t kPendingTimeout = 60000000;
// SPDX-SnippetEnd


L2capEndpoint::L2capEndpoint(net_socket* socket)
	:
	ProtocolSocket(socket),
	fAcceptSemaphore(-1),
	fState(CLOSED),
	fConnection(NULL),
	fChannelID(L2CAP_NULL_CID),
	fDestinationChannelID(L2CAP_NULL_CID)
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	,
	fFixedChannel(0),
	fLEMode(0),
	fLEBound(false),
	fLETxCredits(0),
	fLETxMPS(0),
	fLETxSDU(NULL),
	fLETxFirst(false),
	fLETxSDULength(0),
	fLERxCredits(0),
	fLERxSDU(NULL),
	fCommandDeadline(B_INFINITE_TIMEOUT)
	// SPDX-SnippetEnd
{
	CALLED();

	mutex_init(&fLock, "l2cap endpoint");
	fCommandWait.Init(this, "l2cap endpoint command");

	// Set MTU and flow control settings to defaults
	fChannelConfig.incoming_mtu = L2CAP_MTU_DEFAULT;
	memcpy(&fChannelConfig.incoming_flow, &sDefaultQOS, sizeof(l2cap_qos));

	fChannelConfig.outgoing_mtu = L2CAP_MTU_DEFAULT;
	memcpy(&fChannelConfig.outgoing_flow, &sDefaultQOS, sizeof(l2cap_qos));

	fChannelConfig.flush_timeout = L2CAP_FLUSH_TIMEOUT_DEFAULT;
	fChannelConfig.link_timeout  = L2CAP_LINK_TIMEOUT_DEFAULT;

	fConfigState = {};
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	fLERx = {};
	// SPDX-SnippetEnd

	gStackModule->init_fifo(&fReceiveQueue, "l2cap recv", L2CAP_MTU_MAXIMUM);
	gStackModule->init_fifo(&fSendQueue, "l2cap send", L2CAP_MTU_MAXIMUM);
	gStackModule->init_timer(&fSendTimer, L2capEndpoint::_SendTimer, this);
}


L2capEndpoint::~L2capEndpoint()
{
	CALLED();

	mutex_lock(&fLock);
	mutex_destroy(&fLock);

	ASSERT(fState == CLOSED);

	fCommandWait.NotifyAll(B_ERROR);

	gStackModule->uninit_fifo(&fReceiveQueue);
	gStackModule->uninit_fifo(&fSendQueue);
	gStackModule->wait_for_timer(&fSendTimer);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (fLETxSDU != NULL)
		gBufferModule->free(fLETxSDU);
	if (fLERxSDU != NULL)
		gBufferModule->free(fLERxSDU);
	// SPDX-SnippetEnd
}


status_t
L2capEndpoint::_WaitForStateChange(bigtime_t absoluteTimeout)
{
	channel_status state = fState;
	while (fState == state) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// A request of ours is waiting for its answer: no longer than its
		// deadline. The callers' error paths give the ident back and close.
		const bool signaling = fState == WAIT_FOR_CONNECTION_RSP
			|| fState == CONFIGURATION || fState == WAIT_FOR_DISCONNECTION_RSP;
		bigtime_t until = absoluteTimeout;
		if (signaling && fCommandDeadline < until)
			until = fCommandDeadline;
		status_t status = fCommandWait.Wait(&fLock,
			B_ABSOLUTE_TIMEOUT | B_CAN_INTERRUPT, until);
		if (status == B_TIMED_OUT && signaling && fState == state
			&& system_time() >= fCommandDeadline) {
			dprintf("l2cap: local cid %u: no answer from the device in state"
				" %d, giving up\n", fChannelID, fState);
			return ETIMEDOUT;
		}
		// SPDX-SnippetEnd
		if (status != B_OK)
			return posix_error(status);
	}

	return B_OK;
}


status_t
L2capEndpoint::Open()
{
	CALLED();
	return ProtocolSocket::Open();
}


status_t
L2capEndpoint::Shutdown()
{
	CALLED();
	MutexLocker locker(fLock);

	if (fState == CLOSED) {
		// Nothing to do.
		return B_OK;
	}
	if (fState == LISTEN) {
		delete_sem(fAcceptSemaphore);
		fAcceptSemaphore = -1;
		gSocketModule->set_max_backlog(socket, 0);
		fState = BOUND;
		locker.Unlock();
		return Unbind();
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Bound but never listening or connected (a fixed-channel socket,
	// or bind() without listen()): no channel to close. It went on to
	// ask a command identifier of a NULL connection.
	if (fState == BOUND) {
		locker.Unlock();
		return Unbind();
	}
	// SPDX-SnippetEnd

	status_t status;
	bigtime_t timeout;
	if (gStackModule->is_restarted_syscall())
		timeout = gStackModule->restore_syscall_restart_timeout();
	else
		timeout = gStackModule->set_syscall_restart_timeout(socket->receive.timeout);

	// FIXME: If we are currently waiting for a connection or configuration,
	// we need to wait for that command to return (and free its ident on timeout.)

	while (fState > OPEN) {
		status = _WaitForStateChange(timeout);
		if (status != B_OK)
			return status;
	}
	if (fState == CLOSED)
		return B_OK;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// No answer to our connection request yet, so the device has not told
	// its channel: there is nothing to disconnect. It sent a disconnection
	// request for channel 0 and waited for an answer that never comes.
	// Connect() gives the identifier back when it wakes.
	if (fState == WAIT_FOR_CONNECTION_RSP) {
		_MarkClosed();
		fCommandWait.NotifyAll();
		return B_OK;
	}
	// SPDX-SnippetEnd

	uint8 ident = btCoreData->allocate_command_ident(fConnection, this);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (ident == L2CAP_NULL_IDENT) {
		_MarkClosed();
		return ENOBUFS;
	}
	// SPDX-SnippetEnd
	gSocketModule->acquire_socket(socket);

	status = send_l2cap_disconnection_req(fConnection, ident,
		fDestinationChannelID, fChannelID);
	if (status != B_OK) {
		btCoreData->free_command_ident(fConnection, ident);
		gSocketModule->release_socket(socket);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		_MarkClosed();
		// SPDX-SnippetEnd
		return status;
	}

	fState = WAIT_FOR_DISCONNECTION_RSP;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	fCommandDeadline = system_time() + kResponseTimeout;
	// SPDX-SnippetEnd

	while (fState != CLOSED) {
		status = _WaitForStateChange(timeout);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// As in Connect(): free the identifier unless an answer took it.
		if (status != B_OK) {
			if (fConnection != NULL
				&& l2cap_claim_command_ident(fConnection, ident, this))
				gSocketModule->release_socket(socket);
			// Out of the channel table too: a closed endpoint kept its CID
			// and its socket reference.
			_MarkClosed();
		// SPDX-SnippetEnd
			return status;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		}
		// SPDX-SnippetEnd
	}

	return B_OK;
}


status_t
L2capEndpoint::Close()
{
	return Shutdown();
}


void
L2capEndpoint::Free()
{
	CALLED();
}


status_t
L2capEndpoint::Bind(const struct sockaddr* _address)
{
	const sockaddr_l2cap* address
		= reinterpret_cast<const sockaddr_l2cap*>(_address);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// An LE address first: the address module does not know its
	// length and takes it for empty.
	if (_address != NULL && _address->sa_len == sizeof(sockaddr_l2cap_le))
		return _BindLE(_address);
	// SPDX-SnippetEnd
	if (AddressModule()->is_empty_address(_address, true))
		return B_OK; // We don't need to bind to empty.
	if (!AddressModule()->is_same_family(_address))
		return EAFNOSUPPORT;
	if (address->l2cap_len != sizeof(struct sockaddr_l2cap))
		return EAFNOSUPPORT;

	CALLED();
	MutexLocker _(fLock);

	if (fState != CLOSED)
		return EISCONN;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t queueStatus = _EnsureReceiveQueue();
	if (queueStatus != B_OK)
		return queueStatus;
	// SPDX-SnippetEnd

	status_t status = gL2capEndpointManager.Bind(this, *address);
	if (status != B_OK)
		return status;

	fState = BOUND;
	return B_OK;
}


status_t
L2capEndpoint::Unbind()
{
	CALLED();
	MutexLocker _(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The address module does not know sockaddr_l2cap_le, so an LE bind
	// (fixed channel or LE PSM) looked empty and was never released.
	if (fFixedChannel == 0 && !fLEBound && LocalAddress().IsEmpty(true))
	// SPDX-SnippetEnd
		return EINVAL;

	status_t status = gL2capEndpointManager.Unbind(this);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fState == BOUND) {
		fState = CLOSED;
		_WakeReceiveQueue();
	}
	// SPDX-SnippetEnd
	return B_OK;
}


status_t
L2capEndpoint::Listen(int backlog)
{
	CALLED();
	MutexLocker _(fLock);

	if (fState != BOUND)
		return B_BAD_VALUE;

	fAcceptSemaphore = create_sem(0, "l2cap accept");
	if (fAcceptSemaphore < B_OK) {
		ERROR("%s: Semaphore could not be created\n", __func__);
		return ENOBUFS;
	}

	gSocketModule->set_max_backlog(socket, backlog);

	fState = LISTEN;
	return B_OK;
}


status_t
L2capEndpoint::Connect(const struct sockaddr* _address)
{
	const sockaddr_l2cap* address
		= reinterpret_cast<const sockaddr_l2cap*>(_address);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (_address != NULL && _address->sa_len == sizeof(sockaddr_l2cap_le))
		return _ConnectLE(_address);
	// SPDX-SnippetEnd
	if (!AddressModule()->is_same_family(_address))
		return EAFNOSUPPORT;
	if (address->l2cap_len != sizeof(struct sockaddr_l2cap))
		return EAFNOSUPPORT;

	TRACE("l2cap: connect(\"%s\")\n",
		ConstSocketAddress(AddressModule(), _address).AsString().Data());
	MutexLocker _(fLock);

	status_t status;
	bigtime_t timeout;
	if (gStackModule->is_restarted_syscall()) {
		timeout = gStackModule->restore_syscall_restart_timeout();

		while (fState != CLOSED && fState != OPEN) {
			status = _WaitForStateChange(timeout);
			if (status != B_OK)
				return status;
		}
		return (fState == OPEN) ? B_OK : ECONNREFUSED;
	} else {
		timeout = gStackModule->set_syscall_restart_timeout(socket->send.timeout);
	}

	if (fState == LISTEN)
		return EINVAL;
	if (fState == OPEN)
		return EISCONN;
	if (fState != CLOSED)
		return EALREADY;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = _EnsureReceiveQueue();
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	// Set up route.
	hci_id hid = btCoreData->RouteConnection(address->l2cap_bdaddr);
	if (hid <= 0)
		return ENETUNREACH;

	TRACE("l2cap: %" B_PRId32 " for route %02X:%02X:%02X:%02X:%02X:%02X\n", hid,
		address->l2cap_bdaddr.b[5], address->l2cap_bdaddr.b[4], address->l2cap_bdaddr.b[3],
		address->l2cap_bdaddr.b[2], address->l2cap_bdaddr.b[1], address->l2cap_bdaddr.b[0]);

	fConnection = btCoreData->ConnectionByDestination(
		address->l2cap_bdaddr, hid);
	if (fConnection == NULL)
		return EHOSTUNREACH;

	memcpy(&socket->peer, _address, sizeof(struct sockaddr_l2cap));

	status = gL2capEndpointManager.BindToChannel(this);
	if (status != B_OK)
		return status;

	fConfigState = {};

	uint8 ident = btCoreData->allocate_command_ident(fConnection, this);
	if (ident == L2CAP_NULL_IDENT)
		return ENOBUFS;
	gSocketModule->acquire_socket(socket);

	status = send_l2cap_connection_req(fConnection, ident,
		address->l2cap_psm, fChannelID);
	if (status != B_OK) {
		btCoreData->free_command_ident(fConnection, ident);
		gSocketModule->release_socket(socket);
		return status;
	}

	fState = WAIT_FOR_CONNECTION_RSP;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	fCommandDeadline = system_time() + kResponseTimeout;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whether a request was sent at all, on which link and with which
	// identifier (a DualSense gave no answer on a reconnect, #5550).
	dprintf("l2cap: PSM %#x connection request ident %u local cid %u link"
		" %#x\n", le16toh(address->l2cap_psm), ident, fChannelID,
		fConnection->handle);
	// SPDX-SnippetEnd

	while (fState != CLOSED && fState != OPEN) {
		status = _WaitForStateChange(timeout);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Timed out or interrupted: give the identifier and its socket
		// reference back unless an answer took them first, and close, so
		// a late answer is ignored (review of #4291).
		if (status != B_OK) {
			dprintf("l2cap: PSM %#x local cid %u: given up waiting (state %d,"
				" ident %u): %s\n", le16toh(address->l2cap_psm), fChannelID,
				fState, ident, strerror(status));
			if (fConnection != NULL
				&& l2cap_claim_command_ident(fConnection, ident, this))
				gSocketModule->release_socket(socket);
			// If Connection Response already succeeded, tear down the
			// half-open channel on the remote so it does not block the
			// next open.
			if (fConnection != NULL
				&& fDestinationChannelID != L2CAP_NULL_CID) {
				uint8 closeIdent = btCoreData->allocate_command_ident(
					fConnection, NULL);
				if (closeIdent != L2CAP_NULL_IDENT) {
					send_l2cap_disconnection_req(fConnection, closeIdent,
						fDestinationChannelID, fChannelID);
				}
			}
			_MarkClosed();
		// SPDX-SnippetEnd
			return status;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		}
		// SPDX-SnippetEnd
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// Closed by Shutdown() before any answer came: the identifier and its
	// socket reference are still ours to give back.
	if (fState != OPEN && fConnection != NULL
		&& l2cap_claim_command_ident(fConnection, ident, this))
		gSocketModule->release_socket(socket);
	// SPDX-SnippetEnd
	return (fState == OPEN) ? B_OK : ECONNREFUSED;
}


status_t
L2capEndpoint::Accept(net_socket** _acceptedSocket)
{
	CALLED();
	MutexLocker locker(fLock);

	status_t status;
	bigtime_t timeout;
	if (gStackModule->is_restarted_syscall())
		timeout = gStackModule->restore_syscall_restart_timeout();
	else
		timeout = gStackModule->set_syscall_restart_timeout(socket->receive.timeout);

	do {
		locker.Unlock();

		status = acquire_sem_etc(fAcceptSemaphore, 1, B_ABSOLUTE_TIMEOUT
			| B_CAN_INTERRUPT, timeout);
		if (status != B_OK) {
			if (status == B_TIMED_OUT && socket->receive.timeout == 0)
				return B_WOULD_BLOCK;

			return status;
		}

		locker.Lock();
		status = gSocketModule->dequeue_connected(socket, _acceptedSocket);
	} while (status != B_OK);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The peer's address was taken from the HCI connection when its
	// Connection Request came. A device that opens its channels right after
	// connecting (an Apple keyboard reconnecting) can send it before the
	// controller's Connection Complete event was handled: the connection
	// was then made from that ACL data, without an address, and the server
	// turned the channel away as coming from no one. By now the event is in.
	L2capEndpoint* accepted = (L2capEndpoint*)(*_acceptedSocket)->first_protocol;
	sockaddr_l2cap* peer = (sockaddr_l2cap*)&(*_acceptedSocket)->peer;
	static const bdaddr_t kNullAddress = {{0, 0, 0, 0, 0, 0}};
	if (accepted != NULL) {
		// Under the accepted endpoint's lock: a lost link clears its
		// connection under that lock (_HandleLinkLost()) before the
		// connection is freed. Nothing takes a listening endpoint's lock
		// while it holds a child's, so this order cannot deadlock.
		uint16 channelID;
		{
			MutexLocker acceptedLocker(accepted->fLock);
			// The whole address, with its length: accept() copies only
			// peer.ss_len bytes.
			if (memcmp(&peer->l2cap_bdaddr, &kNullAddress,
					sizeof(bdaddr_t)) == 0
				&& accepted->fConnection != NULL) {
				l2cap_set_peer(peer,
					l2cap_connection_destination(accepted->fConnection),
					peer->l2cap_psm);
			}
			channelID = accepted->ChannelID();
		}
		dprintf("l2cap: accepted PSM %#x local cid %u\n",
			le16toh(peer->l2cap_psm), channelID);
	}
	// SPDX-SnippetEnd

	return status;
}


ssize_t
L2capEndpoint::ReadData(size_t numBytes, uint32 flags, net_buffer** _buffer)
{
	CALLED();
	MutexLocker locker(fLock);

	*_buffer = NULL;

	bigtime_t timeout = 0;
	if ((flags & MSG_DONTWAIT) == 0) {
		if (gStackModule->is_restarted_syscall())
			timeout = gStackModule->restore_syscall_restart_timeout();
		else
			timeout = gStackModule->set_syscall_restart_timeout(socket->receive.timeout);
	}

	if (fState == CLOSED)
		flags |= MSG_DONTWAIT;

	locker.Unlock();
	ssize_t bytes = gStackModule->fifo_dequeue_buffer(&fReceiveQueue, flags, timeout, _buffer);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (bytes == B_WOULD_BLOCK || bytes == B_BAD_SEM_ID) {
		locker.Lock();
		if (fState == CLOSED)
			return ENOTCONN;
	}
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The reader made room: a credit-based channel gives credits again.
	if (bytes >= 0 && fLEMode != 0) {
		locker.Lock();
		_LEReturnCredits();
	}
	// SPDX-SnippetEnd
	return bytes;
}


status_t
L2capEndpoint::SendData(net_buffer* buffer)
{
	CALLED();
	MutexLocker locker(fLock);

	if (buffer == NULL)
		return ENOBUFS;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A fixed channel sends each PDU to the link sendto() names.
	if (fFixedChannel != 0)
		return _SendFixed(buffer);
	// SPDX-SnippetEnd

	if (fState != OPEN)
		return ENOTCONN;

	if (buffer->size > fChannelConfig.outgoing_mtu)
		return EMSGSIZE;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// An SDU of a credit-based channel is 1 byte or more.
	if (fLEMode != 0 && buffer->size == 0)
		return EMSGSIZE;
	// SPDX-SnippetEnd

	status_t status = gStackModule->fifo_enqueue_buffer(&fSendQueue, buffer);
	if (status != B_OK)
		return status;

	if (!gStackModule->is_timer_active(&fSendTimer))
		gStackModule->set_timer(&fSendTimer, 0);

	return B_OK;
}


status_t
L2capEndpoint::ReceiveData(net_buffer* buffer)
{
	CALLED();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (fLEMode != 0)
		return _ReceiveLECredit(buffer);
	// SPDX-SnippetEnd
	// FIXME: Check address specified in net_buffer!
	status_t status = gStackModule->fifo_enqueue_buffer(&fReceiveQueue, buffer);

	if (status == B_OK)
		gSocketModule->notify(socket, B_SELECT_READ, Receivable());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	else {
		// The buffer is handed over (l2cap_receive_data() owns it);
		// a full queue leaked it.
		gBufferModule->free(buffer);
	}
	// SPDX-SnippetEnd

	return status;
}


/*static*/ void
L2capEndpoint::_SendTimer(net_timer* timer, void* _endpoint)
{
	L2capEndpoint* endpoint = (L2capEndpoint*)_endpoint;

	MutexLocker locker(endpoint->fLock);
	if (!locker.IsLocked() || gStackModule->is_timer_active(timer))
		return;

	endpoint->_SendQueued();
}


void
L2capEndpoint::_SendQueued()
{
	CALLED();
	ASSERT_LOCKED_MUTEX(&fLock);

	if (fState != OPEN)
		return;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (fLEMode != 0) {
		_SendLECreditQueued();
		return;
	}
	// SPDX-SnippetEnd

	net_buffer* buffer;
	while (gStackModule->fifo_dequeue_buffer(&fSendQueue, MSG_DONTWAIT, 0, &buffer) >= 0) {
		NetBufferPrepend<l2cap_basic_header> header(buffer);
		if (header.Status() != B_OK) {
			ERROR("%s: header could not be prepended!\n", __func__);
			gBufferModule->free(buffer);
			continue;
		}

		header->length = B_HOST_TO_LENDIAN_INT16(buffer->size - sizeof(l2cap_basic_header));
		header->dcid = B_HOST_TO_LENDIAN_INT16(fDestinationChannelID);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Written back before the buffer goes: PostACL() owns it, and
		// the destructor wrote into it afterwards.
		header.Sync();
		// SPDX-SnippetEnd
		buffer->type = fConnection->handle;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Through the send thread, not under this endpoint's lock
		// (l2cap_tx.cpp).
		l2cap_post_acl(fConnection->ndevice->index, buffer);
		// SPDX-SnippetEnd
	}
}


ssize_t
L2capEndpoint::Sendable()
{
	CALLED();
	MutexLocker locker(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A fixed-channel socket is never connected; it can always send.
	if (fFixedChannel != 0)
		return socket->send.buffer_size;
	// SPDX-SnippetEnd
	if (fState != OPEN) {
		if (_IsEstablishing())
			return 0;
		return EPIPE;
	}

	MutexLocker fifoLocker(fSendQueue.lock);
	return (fSendQueue.max_bytes - fSendQueue.current_bytes);
}


ssize_t
L2capEndpoint::Receivable()
{
	CALLED();
	MutexLocker locker(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
	// SPDX-License-Identifier: MIT
	// From RenkuOS 1bdaf62e8f by atomozero: a listening socket is readable
	// while channels wait for accept(), as with TCP, so select() and poll()
	// also see one that came before they were called.
	if (fState == LISTEN)
		return gSocketModule->count_connected(socket);
	// SPDX-SnippetEnd

	MutexLocker fifoLocker(fReceiveQueue.lock);
	return fReceiveQueue.current_bytes;
}


void
L2capEndpoint::_HandleCommandRejected(uint8 ident, uint16 reason,
	const l2cap_command_reject_data& data)
{
	CALLED();
	MutexLocker locker(fLock);

	switch (fState) {
		case WAIT_FOR_CONNECTION_RSP:
			// Connection request was rejected. Reset state.
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			_MarkClosed();
			// SPDX-SnippetEnd
			socket->error = ECONNREFUSED;
		break;

		case CONFIGURATION:
			// TODO: Adjust and resend configuration request.
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// Nothing resends it, so connect() waited forever. Close.
			_MarkClosed();
			socket->error = ECONNREFUSED;
		break;

		case WAIT_FOR_DISCONNECTION_RSP:
			// The remote refused our disconnection request; the channel is
			// gone for us either way, and shutdown() waited forever.
			_MarkClosed();
			// SPDX-SnippetEnd
		break;

	default:
		ERROR("l2cap: unknown command unexpectedly rejected (ident %d)\n", ident);
		break;
	}

	fCommandWait.NotifyAll();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
L2capEndpoint::_HandleBadResponse(uint8 ident)
{
	CALLED();
	MutexLocker locker(fLock);

	ERROR("l2cap: unusable answer to our command (ident %d, state %d)\n",
		ident, fState);
	switch (fState) {
		case WAIT_FOR_CONNECTION_RSP:
		case CONFIGURATION:
			_MarkClosed();
			socket->error = ECONNABORTED;
			break;
		case WAIT_FOR_DISCONNECTION_RSP:
			_MarkClosed();
			break;
		default:
			break;
	}

	fCommandWait.NotifyAll();
}


void
L2capEndpoint::_HandleLinkLost()
{
	CALLED();
	MutexLocker locker(fLock);

	// The channel leaves the table with the link: a zombie at its CID let
	// any device's Disconnection or Configuration Request reach this
	// endpoint and answer on a NULL connection (kernel panic).
	// If this is an incoming child (pending or already queued for accept),
	// abort it after releasing fLock so accept() does not hand out a dead
	// socket or leak a backlog slot, matching TCP.
	bool abortChild = gSocketModule->has_parent(socket);
	fAcceptSemaphore = -1;
	fConnection = NULL;
	_MarkClosed();
	fCommandWait.NotifyAll();
	locker.Unlock();
	if (abortChild)
		gSocketModule->set_aborted(socket);
}
// SPDX-SnippetEnd


void
L2capEndpoint::_HandleConnectionReq(HciConnection* connection,
	uint8 ident, uint16 psm, uint16 scid)
{
	MutexLocker locker(fLock);
	if (fState != LISTEN) {
		send_l2cap_connection_rsp(connection, ident, 0, scid,
			l2cap_connection_rsp::RESULT_PSM_NOT_SUPPORTED, 0);
		return;
	}
	locker.Unlock();

	net_socket* newSocket;
	status_t status = gSocketModule->spawn_pending_socket(socket, &newSocket);
	if (status != B_OK) {
		ERROR("l2cap: could not spawn child for endpoint: %s\n", strerror(status));
		send_l2cap_connection_rsp(connection, ident, 0, scid,
			l2cap_connection_rsp::RESULT_NO_RESOURCES, 0);
		return;
	}

	L2capEndpoint* endpoint = (L2capEndpoint*)newSocket->first_protocol;
	MutexLocker newEndpointLocker(endpoint->fLock);

	status = gL2capEndpointManager.BindToChannel(endpoint);
	if (status != B_OK) {
		ERROR("l2cap: could not allocate channel for endpoint: %s\n", strerror(status));
		send_l2cap_connection_rsp(connection, ident, 0, scid,
			l2cap_connection_rsp::RESULT_NO_RESOURCES, 0);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// The spawned child stayed pending forever; drop it, as TCP does for
		// a child that was never accepted.
		newEndpointLocker.Unlock();
		gSocketModule->set_aborted(newSocket);
		// SPDX-SnippetEnd
		return;
	}

	endpoint->fAcceptSemaphore = fAcceptSemaphore;

	endpoint->fConnection = connection;
	endpoint->fState = CONFIGURATION;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The child's peer is the device that opened the channel. Nothing set
	// it, so its length stayed 0 and accept() handed out no address: every
	// HID or AVDTP channel a device opened itself reached bluetooth_server
	// and bluetooth_audio from 00:00:00:00:00:00 and was refused as "not
	// paired" (a DualSense paired a second time, G4 of #5516). The LE
	// credit channels already did this (_SpawnLECredit()). An address
	// still unknown here is filled in by Accept().
	l2cap_set_peer((sockaddr_l2cap*)&newSocket->peer,
		l2cap_connection_destination(connection), htole16(psm));
	// SPDX-SnippetEnd

	endpoint->fDestinationChannelID = scid;

	send_l2cap_connection_rsp(connection, ident, endpoint->fChannelID, scid,
		l2cap_connection_rsp::RESULT_SUCCESS, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Core Spec Vol 3, Part A, 6.1 and Linux net/bluetooth/l2cap_core.c
	// l2cap_connect_req(): send our Configuration Request immediately on
	// entering CONFIG state instead of waiting for the peer's request first.
	dprintf("l2cap: incoming PSM %#x local cid %u remote cid %u link %#x"
		" -> CONFIG\n", psm, endpoint->fChannelID, scid, connection->handle);
	endpoint->_SendChannelConfig();
	// SPDX-SnippetEnd
}


void
L2capEndpoint::_HandleConnectionRsp(uint8 ident, const l2cap_connection_rsp& response)
{
	CALLED();
	MutexLocker locker(fLock);
	fCommandWait.NotifyAll();

	if (fState != WAIT_FOR_CONNECTION_RSP) {
		ERROR("l2cap: unexpected connection response, scid=%d, state=%d\n",
			response.scid, fState);
		send_l2cap_command_reject(fConnection, ident,
			l2cap_command_reject::REJECTED_INVALID_CID, 0, response.scid, response.dcid);
		return;
	}

	if (fChannelID != response.scid) {
		ERROR("l2cap: invalid connection response, mismatched SCIDs (%d, %d)\n",
			fChannelID, response.scid);
		send_l2cap_command_reject(fConnection, ident,
			l2cap_command_reject::REJECTED_INVALID_CID, 0, response.scid, response.dcid);
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	{
		uint16 psm = 0;
		if (socket != NULL) {
			psm = reinterpret_cast<sockaddr_l2cap*>(&socket->peer)->l2cap_psm;
		}
		if (psm == 0x0019 || response.result
			!= l2cap_connection_rsp::RESULT_SUCCESS) {
			dprintf("l2cap: PSM %#x connection response result %u status %u"
				" scid %u dcid %u\n", psm, response.result, response.status,
				response.scid, response.dcid);
		}
	}
	// SPDX-SnippetEnd
	if (response.result == l2cap_connection_rsp::RESULT_PENDING) {
		// The connection is still pending on the remote end.
		// We will receive another CONNECTION_RSP later.

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		fCommandDeadline = system_time() + kPendingTimeout;
		// SPDX-SnippetEnd
		return;
	} else if (response.result != l2cap_connection_rsp::RESULT_SUCCESS) {
		// Some error response.
		// TODO: Translate `result` if possible?
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		_MarkClosed();
		// SPDX-SnippetEnd
		socket->error = ECONNREFUSED;
		fCommandWait.NotifyAll();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// It went on into CONFIGURATION and sent a configuration request
		// for a refused channel.
		return;
		// SPDX-SnippetEnd
	}

	// Success: channel is now open for configuration.
	fState = CONFIGURATION;
	fDestinationChannelID = response.dcid;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	fCommandDeadline = system_time() + kResponseTimeout;
	// SPDX-SnippetEnd

	_SendChannelConfig();
}


void
L2capEndpoint::_SendChannelConfig()
{
	uint16* mtu = NULL;
	if (fChannelConfig.incoming_mtu != L2CAP_MTU_DEFAULT)
		mtu = &fChannelConfig.incoming_mtu;

	uint16* flush_timeout = NULL;
	if (fChannelConfig.flush_timeout != L2CAP_FLUSH_TIMEOUT_DEFAULT)
		flush_timeout = &fChannelConfig.flush_timeout;

	l2cap_qos* flow = NULL;
	if (memcmp(&sDefaultQOS, &fChannelConfig.outgoing_flow,
			sizeof(fChannelConfig.outgoing_flow)) != 0) {
		flow = &fChannelConfig.outgoing_flow;
	}

	uint8 ident = btCoreData->allocate_command_ident(fConnection, this);
	if (ident == L2CAP_NULL_IDENT) {
		// TODO: Retry later?
		return;
	}
	gSocketModule->acquire_socket(socket);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// send_l2cap_configuration_req() takes (mtu, flush_timeout, flow); they
	// were swapped here.
	status_t status = send_l2cap_configuration_req(fConnection, ident,
		fDestinationChannelID, 0, mtu, flush_timeout, flow);
	// SPDX-SnippetEnd
	if (status != B_OK) {
		btCoreData->free_command_ident(fConnection, ident);
		gSocketModule->release_socket(socket);
		socket->error = status;
		return;
	}

	fConfigState.out = ConfigState::SENT;
}


void
L2capEndpoint::_HandleConfigurationReq(uint8 ident, uint16 flags,
	uint16* mtu, uint16* flush_timeout, l2cap_qos* flow)
{
	CALLED();
	MutexLocker locker(fLock);
	fCommandWait.NotifyAll();

	if (fState != CONFIGURATION && fState != OPEN) {
		ERROR("l2cap: unexpected configuration req: invalid channel state (cid=%d, state=%d)\n",
			fChannelID, fState);
		send_l2cap_configuration_rsp(fConnection, ident, fDestinationChannelID, 0,
			l2cap_configuration_rsp::RESULT_REJECTED, NULL);
		return;
	}

	if (fState == OPEN) {
		// Re-configuration.
		fConfigState = {};
		fState = CONFIGURATION;
	}

	// Process options.
	// TODO: Validate parameters!
	if (mtu != NULL && *mtu != fChannelConfig.outgoing_mtu)
		fChannelConfig.outgoing_mtu = *mtu;
	if (flush_timeout != NULL && *flush_timeout != fChannelConfig.flush_timeout)
		fChannelConfig.flush_timeout = *flush_timeout;
	if (flow != NULL)
		fChannelConfig.incoming_flow = *flow;

	send_l2cap_configuration_rsp(fConnection, ident, fDestinationChannelID, 0,
		l2cap_configuration_rsp::RESULT_SUCCESS, NULL);

	if ((flags & L2CAP_CFG_FLAG_CONTINUATION) != 0) {
		// More options are coming, just keep waiting.
		return;
	}

	// We now have all options.
	fConfigState.in = ConfigState::DONE;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	dprintf("l2cap: config req cid %u flags %#x (in %u out %u)\n",
		fChannelID, flags, fConfigState.in, fConfigState.out);
	// SPDX-SnippetEnd

	if (fConfigState.out < ConfigState::SENT)
		_SendChannelConfig();
	else if (fConfigState.out == ConfigState::DONE)
		_MarkEstablished();
}


void
L2capEndpoint::_HandleConfigurationRsp(uint8 ident, uint16 scid, uint16 flags,
	uint16 result, uint16* mtu, uint16* flush_timeout, l2cap_qos* flow)
{
	CALLED();
	MutexLocker locker(fLock);
	fCommandWait.NotifyAll();

	if (fState != CONFIGURATION) {
		ERROR("l2cap: unexpected configuration rsp: invalid channel state (cid=%d, state=%d)\n",
			fChannelID, fState);
		send_l2cap_command_reject(fConnection, ident,
			l2cap_command_reject::REJECTED_INVALID_CID, 0, scid, fChannelID);
		return;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// In a Configuration Response, Source CID is the requester's own local
	// channel (fChannelID), matching Linux l2cap_config_rsp ->
	// l2cap_get_chan_by_scid.
	// SPDX-SnippetEnd
	if (scid != fChannelID) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		ERROR("l2cap: unexpected configuration rsp: invalid source channel (cid=%d, remote=%d, scid=%d)\n",
			fChannelID, fDestinationChannelID, scid);
		// SPDX-SnippetEnd
		send_l2cap_command_reject(fConnection, ident,
			l2cap_command_reject::REJECTED_INVALID_CID, 0, scid, fChannelID);
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (socket != NULL
		&& reinterpret_cast<sockaddr_l2cap*>(&socket->peer)->l2cap_psm
			== 0x0019) {
		dprintf("l2cap: PSM 0x19 config response result %u scid %u"
			" flags %#x\n", result, scid, flags);
	}
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	dprintf("l2cap: config rsp cid %u result %u flags %#x (in %u out %u)\n",
		fChannelID, result, flags, fConfigState.in, fConfigState.out);
	// SPDX-SnippetEnd
	// TODO: Validate parameters!
	if (result == l2cap_configuration_rsp::RESULT_PENDING) {
		// We will receive another CONFIGURATION_RSP later.
		return;
	} else if (result == l2cap_configuration_rsp::RESULT_UNACCEPTABLE_PARAMS) {
		// The acceptable parameters are specified in options.
		if (mtu != NULL && *mtu != fChannelConfig.incoming_mtu)
			fChannelConfig.incoming_mtu = *mtu;
		if (flush_timeout != NULL && *flush_timeout != fChannelConfig.flush_timeout)
			fChannelConfig.flush_timeout = *flush_timeout;
	} else if (result == l2cap_configuration_rsp::RESULT_FLOW_SPEC_REJECTED) {
		if (flow != NULL)
			fChannelConfig.outgoing_flow = *flow;
	} else if (result != l2cap_configuration_rsp::RESULT_SUCCESS) {
		ERROR("l2cap: unhandled configuration response! (result=%d)\n",
			result);
		return;
	}

	if ((flags & L2CAP_CFG_FLAG_CONTINUATION) != 0) {
		// More options are coming, just keep waiting.
		return;
	}

	if (result != l2cap_configuration_rsp::RESULT_SUCCESS) {
		// Resend configuration request to try again.
		_SendChannelConfig();
		return;
	}

	// We now have all options.
	fConfigState.out = ConfigState::DONE;

	if (fConfigState.in == ConfigState::DONE)
		_MarkEstablished();
}


status_t
L2capEndpoint::_MarkEstablished()
{
	CALLED();
	ASSERT_LOCKED_MUTEX(&fLock);

	fState = OPEN;
	fCommandWait.NotifyAll();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	uint16 psm = 0;
	if (socket != NULL)
		psm = le16toh(reinterpret_cast<sockaddr_l2cap*>(&socket->peer)->l2cap_psm);
	dprintf("l2cap: open PSM %#x local cid %u remote cid %u (parent %d)\n",
		psm, fChannelID, fDestinationChannelID,
		gSocketModule->has_parent(socket) ? 1 : 0);
	// SPDX-SnippetEnd

	status_t error = B_OK;
	if (gSocketModule->has_parent(socket)) {
		error = gSocketModule->set_connected(socket);
		if (error == B_OK) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			dprintf("l2cap: queued PSM %#x local cid %u for accept\n",
				psm, fChannelID);
			// SPDX-SnippetEnd
			release_sem(fAcceptSemaphore);
			fAcceptSemaphore = -1;
		} else {
			ERROR("%s: could not set endpoint %p connected: %s\n", __func__, this,
				strerror(error));
		}
	}

	return error;
}


void
L2capEndpoint::_HandleDisconnectionReq(uint8 ident, uint16 scid)
{
	CALLED();
	MutexLocker locker(fLock);
	fCommandWait.NotifyAll();

	if (scid != fDestinationChannelID) {
		ERROR("l2cap: unexpected disconnection req: invalid source channel (cid=%d, scid=%d)\n",
			fChannelID, scid);
		send_l2cap_command_reject(fConnection, ident,
			l2cap_command_reject::REJECTED_INVALID_CID, 0, scid, fChannelID);
		return;
	}

	if (fState != WAIT_FOR_DISCONNECTION_RSP)
		fState = RECEIVED_DISCONNECTION_REQ;

	// The dcid/scid are the same as in the REQ command.
	status_t status = send_l2cap_disconnection_rsp(fConnection, ident, fChannelID, scid);
	if (status != B_OK) {
		// TODO?
		return;
	}

	_MarkClosed();
}


void
L2capEndpoint::_HandleDisconnectionRsp(uint8 ident, uint16 dcid, uint16 scid)
{
	CALLED();
	MutexLocker locker(fLock);
	fCommandWait.NotifyAll();

	if (fState != WAIT_FOR_DISCONNECTION_RSP) {
		ERROR("l2cap: unexpected disconnection rsp (cid=%d, scid=%d)\n",
			fChannelID, scid);
		send_l2cap_command_reject(fConnection, ident,
			l2cap_command_reject::REJECTED_INVALID_CID, 0, scid, fChannelID);
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Both CIDs must match (Core 5.4, Vol 3, Part A, 4.7).
	if (dcid != fDestinationChannelID || scid != fChannelID) {
	// SPDX-SnippetEnd
		ERROR("l2cap: unexpected disconnection rsp: mismatched CIDs (dcid=%d, scid=%d)\n",
			dcid, scid);
		return;
	}

	_MarkClosed();
}


void
L2capEndpoint::_MarkClosed()
{
	CALLED();
	ASSERT_LOCKED_MUTEX(&fLock);

	fState = CLOSED;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The send timer and anything still queued belong to the channel that
	// just went away. A timer that fires after this sees CLOSED and returns.
	// cancel_timer() from inside the timer callback only disarms it.
	gStackModule->cancel_timer(&fSendTimer);
	net_buffer* queued;
	while (gStackModule->fifo_dequeue_buffer(&fSendQueue, MSG_DONTWAIT, 0,
			&queued) >= 0)
		gBufferModule->free(queued);
	// SPDX-SnippetEnd

	socket->error = ENOTCONN;
	gSocketModule->notify(socket, B_SELECT_ERROR, ENOTCONN);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Wake any thread blocked in ReadData() (fifo_dequeue_buffer() waits on
	// fReceiveQueue.notify until it is deleted; without this, HIDHost's
	// reader threads stayed blocked after LinkDown() and kept the old
	// channels open across a reconnect, #5549).
	_WakeReceiveQueue();
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Only a bound channel: an LE connect() that failed before it got
	// one closes here too.
	if (fChannelID != L2CAP_NULL_CID)
	// SPDX-SnippetEnd
	gL2capEndpointManager.UnbindFromChannel(this);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
L2capEndpoint::_EnsureReceiveQueue()
{
	ASSERT_LOCKED_MUTEX(&fLock);

	MutexLocker fifoLocker(fReceiveQueue.lock);
	if (fReceiveQueue.notify >= 0)
		return B_OK;

	fReceiveQueue.notify = create_sem(0, "l2cap recv");
	if (fReceiveQueue.notify < 0)
		return ENOBUFS;
	// Leave fReceiveQueue.waiting alone: a reader that already incremented
	// it before releasing the fifo lock may still block on the new semaphore
	// and must still be woken by base_fifo_enqueue_buffer().
	return B_OK;
}


void
L2capEndpoint::_WakeReceiveQueue()
{
	ASSERT_LOCKED_MUTEX(&fLock);

	sem_id notify;
	{
		MutexLocker fifoLocker(fReceiveQueue.lock);
		notify = fReceiveQueue.notify;
		fReceiveQueue.notify = -1;
	}
	if (notify >= 0)
		delete_sem(notify);
}
// SPDX-SnippetEnd
