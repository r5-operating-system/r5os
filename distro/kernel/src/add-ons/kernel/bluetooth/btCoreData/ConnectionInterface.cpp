/*
 * Copyright 2008 Oliver Ruiz Dorantes, oliver.ruiz.dorantes_at_gmail.com
 * All rights reserved. Distributed under the terms of the MIT License.
 */

#include <util/DoublyLinkedList.h>
#include <util/AutoLock.h>

#include <net_protocol.h>

#include <bluetooth/bluetooth.h>
#include <bluetooth/bdaddrUtils.h>
#include <bluetooth/L2CAP/btL2CAP.h>

#include <btDebug.h>
#include <btModules.h>

#include <l2cap.h>

#include "ConnectionInterface.h"

struct net_protocol_module_info* L2cap = NULL;
extern net_buffer_module_info* gBufferModule;


HciConnection::HciConnection(hci_id hid)
{
	mutex_init(&fLock, "HciConnection");
	Hid = hid;
	fNextIdent = L2CAP_FIRST_CID;

	// TODO: This doesn't really belong here...
	interface_address = {};
	address_dl = {};
	interface_address.local = (struct sockaddr*)&address_dl;
	interface_address.destination = (struct sockaddr*)&address_dest;
	address_dl.sdl_index = Hid;
}


HciConnection::~HciConnection()
{
	mutex_destroy(&fLock);
}


HciConnection*
AddConnection(uint16 handle, int type, const bdaddr_t& dst, hci_id hid)
{
	// Create connection descriptor

	HciConnection* conn = ConnectionByHandle(handle, hid);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A descriptor that acl.cpp made for early data, or a second Connection
	// Complete, is updated; it was added to the list a second time, which
	// broke the list (an LE device often sends before the LE Connection
	// Complete event is seen; docs/BLUETOOTH.md, step 6).
	const bool known = conn != NULL;
	// SPDX-SnippetEnd
	if (conn != NULL)
		goto update;

	conn = new (std::nothrow) HciConnection(hid);
	if (conn == NULL)
		goto bail;

	// memset(conn, 0, sizeof(HciConnection));

	conn->currentRxPacket = NULL;
	conn->currentRxExpectedLength = 0;
update:
	// fill values
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Under the connection's lock: a descriptor made for early ACL data is
	// already in the list, and L2CAP copies the address of a channel the
	// device opened under that lock (L2capEndpoint.cpp,
	// l2cap_connection_destination()). No locker object: the goto to
	// bail below must not cross its initialisation.
	mutex_lock(&conn->fLock);
	// SPDX-SnippetEnd
	bdaddrUtils::Copy(conn->destination, dst);
	{
	sockaddr_l2cap* destination = (sockaddr_l2cap*)&conn->address_dest;
	destination->l2cap_len = sizeof(sockaddr_l2cap);
	destination->l2cap_family = AF_BLUETOOTH;
	destination->l2cap_bdaddr = dst;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_unlock(&conn->fLock);
	// SPDX-SnippetEnd
	conn->type = type;
	conn->handle = handle;
	conn->status = HCI_CONN_OPEN;
	conn->mtu = L2CAP_MTU_MINIMUM; // TODO: give the mtu to the connection

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (!known) {
		MutexLocker _(&sConnectionListLock);
		sConnectionList.Add(conn);
	// SPDX-SnippetEnd
	}

bail:
	return conn;
}


status_t
RemoveConnection(const bdaddr_t& destination, hci_id hid)
{
	HciConnection*	conn = ConnectionByDestination(destination, hid);

	if (conn == NULL)
		return B_ERROR;

	// if the device is still part of the list, remove it
	if (conn->GetDoublyLinkedListLink()->next != NULL
		|| conn->GetDoublyLinkedListLink()->previous != NULL
		|| conn == sConnectionList.Head()) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Out of the list first, then the endpoints: an LE connect() that
		// bound after the endpoints were told sees the connection gone
		// (L2capEndpoint::_ConnectLE()), one that bound before is told.
		// SPDX-SnippetEnd
		MutexLocker locker(&sConnectionListLock);
		sConnectionList.Remove(conn);
		locker.Unlock();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		DisconnectL2capEndpoints(conn);
		// SPDX-SnippetEnd

		delete conn;
		return B_OK;
	}
	return B_ERROR;
}


status_t
RemoveConnection(uint16 handle, hci_id hid)
{
	HciConnection*	conn = ConnectionByHandle(handle, hid);

	if (conn == NULL)
		return B_ERROR;

	// if the device is still part of the list, remove it
	if (conn->GetDoublyLinkedListLink()->next != NULL
		|| conn->GetDoublyLinkedListLink()->previous != NULL
		|| conn == sConnectionList.Head()) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// See above: out of the list before the endpoints are told.
		// SPDX-SnippetEnd
		MutexLocker locker(&sConnectionListLock);
		sConnectionList.Remove(conn);
		locker.Unlock();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		DisconnectL2capEndpoints(conn);
		// SPDX-SnippetEnd

		delete conn;
		return B_OK;
	}

	return B_ERROR;
}


status_t
DisconnectL2capEndpoints(HciConnection* conn)
{
	status_t status = B_OK;
	if (L2cap == NULL)
		status = get_module(NET_BLUETOOTH_L2CAP_NAME, (module_info**)&L2cap);
	if (status != B_OK) {
		ERROR("%s: cannot get module \"%s\"\n", __func__,
			NET_BLUETOOTH_L2CAP_NAME);
		return status;
	} // TODO: someone put it

	// Inform the L2CAP module this connection is about to be gone.
	net_buffer* error = gBufferModule->create(128);
	sockaddr_l2cap source = {};
	source.l2cap_bdaddr = conn->destination;
	error->source = (struct sockaddr*)&source;
	error->interface_address = &conn->interface_address;
	status = L2cap->error_received(B_NET_ERROR_UNREACH_HOST, NULL, error);
	if (status != B_OK) {
		error->interface_address = NULL;
		gBufferModule->free(error);
		return status;
	}

	return status;
}


hci_id
RouteConnection(const bdaddr_t& destination)
{
	MutexLocker _(&sConnectionListLock);
	HciConnection* conn;

	DoublyLinkedList<HciConnection>::Iterator iterator
		= sConnectionList.GetIterator();
	while (iterator.HasNext()) {

		conn = iterator.Next();
		if (bdaddrUtils::Compare(conn->destination, destination)) {
			return conn->Hid;
		}
	}

	return -1;
}


HciConnection*
ConnectionByHandle(uint16 handle, hci_id hid)
{
	MutexLocker _(&sConnectionListLock);
	HciConnection*	conn;

	DoublyLinkedList<HciConnection>::Iterator iterator
		= sConnectionList.GetIterator();
	while (iterator.HasNext()) {

		conn = iterator.Next();
		if (conn->Hid == hid && conn->handle == handle) {
			return conn;
		}
	}

	return NULL;
}


HciConnection*
ConnectionByDestination(const bdaddr_t& destination, hci_id hid)
{
	MutexLocker _(&sConnectionListLock);

	DoublyLinkedList<HciConnection>::Iterator iterator
		= sConnectionList.GetIterator();
	while (iterator.HasNext()) {

		HciConnection* conn = iterator.Next();
		if (conn->Hid == hid
			&& bdaddrUtils::Compare(conn->destination, destination)) {
			return conn;
		}
	}

	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
HciConnection*
R5ConnectionByType(const bdaddr_t& destination, hci_id hid, int type,
	uint16* _handle)
{
	MutexLocker _(&sConnectionListLock);

	DoublyLinkedList<HciConnection>::Iterator iterator
		= sConnectionList.GetIterator();
	while (iterator.HasNext()) {
		HciConnection* conn = iterator.Next();
		if (conn->Hid == hid && conn->type == type
			&& bdaddrUtils::Compare(conn->destination, destination)) {
			if (_handle != NULL)
				*_handle = conn->handle;
			return conn;
		}
	}
	return NULL;
}
// SPDX-SnippetEnd


uint8
allocate_command_ident(HciConnection* conn, void* pointer)
{
	MutexLocker _(&conn->fLock);

	uint8 ident = conn->fNextIdent + 1;

	if (ident < L2CAP_FIRST_IDENT)
		ident = L2CAP_FIRST_IDENT;

	while (ident != conn->fNextIdent) {
		if (conn->fInUseIdents.Find(ident) == conn->fInUseIdents.End()) {
			conn->fInUseIdents.Insert(ident, pointer);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The search starts after the last identifier handed out. It
			// was never moved on, so every request whose answer had come
			// got the same identifier again (65 for all of them), while
			// "a different Identifier shall be used for each successive
			// command" (Core 6.0, Vol 3, Part A, 4). Linux takes the next
			// one each time (l2cap_get_ident(), net/bluetooth/l2cap_core.c).
			conn->fNextIdent = ident;
			// SPDX-SnippetEnd
			return ident;
		}

		ident++;
		if (ident < L2CAP_FIRST_IDENT)
			ident = L2CAP_FIRST_IDENT;
	}

	return L2CAP_NULL_IDENT;
}


void*
lookup_command_ident(HciConnection* conn, uint8 ident)
{
	MutexLocker _(&conn->fLock);

	auto iter = conn->fInUseIdents.Find(ident);
	if (iter == conn->fInUseIdents.End())
		return NULL;

	return iter->Value();
}


void
free_command_ident(HciConnection* conn, uint8 ident)
{
	MutexLocker _(&conn->fLock);
	conn->fInUseIdents.Remove(ident);
}
