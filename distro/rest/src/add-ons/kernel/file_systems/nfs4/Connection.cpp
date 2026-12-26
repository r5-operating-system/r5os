/*
 * Copyright 2012-2013 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "Connection.h"

#include <arpa/inet.h>
#include <errno.h>
#ifdef USER
#include <netdb.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <AutoDeleter.h>
#ifdef _KERNEL_MODE
#include <net/dns_resolver.h>
#endif
#include <util/kernel_cpp.h>
#include <util/Random.h>


#define NFS4_PORT		2049

#define	LAST_FRAGMENT	0x80000000
#define MAX_PACKET_SIZE	65535

#define NFS_MIN_PORT	665


bool
PeerAddress::operator==(const PeerAddress& address)
{
	return memcmp(&fAddress, &address.fAddress, sizeof(fAddress)) == 0
		&& fProtocol == address.fProtocol;
}


bool
PeerAddress::operator<(const PeerAddress& address)
{
	int compare = memcmp(&fAddress, &address.fAddress, sizeof(fAddress));
	return compare < 0 || (compare == 0 && fProtocol < address.fProtocol);
}


PeerAddress&
PeerAddress::operator=(const PeerAddress& address)
{
	fAddress = address.fAddress;
	fProtocol = address.fProtocol;
	return *this;
}


PeerAddress::PeerAddress()
	:
	fProtocol(0)
{
	memset(&fAddress, 0, sizeof(fAddress));
}


PeerAddress::PeerAddress(int networkFamily)
	:
	fProtocol(0)
{
	ASSERT(networkFamily == AF_INET || networkFamily == AF_INET6);

	memset(&fAddress, 0, sizeof(fAddress));

	fAddress.ss_family = networkFamily;
	switch (networkFamily) {
		case AF_INET:
			fAddress.ss_len = sizeof(sockaddr_in);
			break;
		case AF_INET6:
			fAddress.ss_len = sizeof(sockaddr_in6);
			break;
	}
}


const char*
PeerAddress::ProtocolString() const
{
	static const char* tcpName = "tcp";
	static const char* udpName = "udp";
	static const char* unknown = "";

	switch (fProtocol) {
		case IPPROTO_TCP:
			return tcpName;
		case IPPROTO_UDP:
			return udpName;
		default:
			return unknown;
	}
}


void
PeerAddress::SetProtocol(const char* protocol)
{
	ASSERT(protocol != NULL);

	if (strcmp(protocol, "tcp") == 0)
		fProtocol = IPPROTO_TCP;
	else if (strcmp(protocol, "udp") == 0)
		fProtocol = IPPROTO_UDP;
}


char*
PeerAddress::UniversalAddress() const
{
	char* uAddr = reinterpret_cast<char*>(malloc(INET6_ADDRSTRLEN + 16));
	if (uAddr == NULL)
		return NULL;

	if (inet_ntop(fAddress.ss_family, InAddr(), uAddr, AddressSize()) == NULL)
		return NULL;

	char port[16];
	sprintf(port, ".%d.%d", Port() >> 8, Port() & 0xff);
	strcat(uAddr, port);

	return uAddr;
}


socklen_t
PeerAddress::AddressSize() const
{
	switch (Family()) {
		case AF_INET:
			return sizeof(sockaddr_in);
		case AF_INET6:
			return sizeof(sockaddr_in6);
		default:
			return 0;
	}
}


uint16
PeerAddress::Port() const
{
	uint16 port;

	switch (Family()) {
		case AF_INET:
			port = reinterpret_cast<const sockaddr_in*>(&fAddress)->sin_port;
			break;
		case AF_INET6:
			port = reinterpret_cast<const sockaddr_in6*>(&fAddress)->sin6_port;
			break;
		default:
			port = 0;
	}

	return ntohs(port);
}


void
PeerAddress::SetPort(uint16 port)
{
	port = htons(port);

	switch (Family()) {
		case AF_INET:
			reinterpret_cast<sockaddr_in*>(&fAddress)->sin_port = port;
			break;
		case AF_INET6:
			reinterpret_cast<sockaddr_in6*>(&fAddress)->sin6_port = port;
			break;
	}
}

const void*
PeerAddress::InAddr() const
{
	switch (Family()) {
		case AF_INET:
			return &reinterpret_cast<const sockaddr_in*>(&fAddress)->sin_addr;
		case AF_INET6:
			return &reinterpret_cast<const sockaddr_in6*>(&fAddress)->sin6_addr;
		default:
			return NULL;
	}
}


size_t
PeerAddress::InAddrSize() const
{
	switch (Family()) {
		case AF_INET:
			return sizeof(in_addr);
		case AF_INET6:
			return sizeof(in6_addr);
		default:
			return 0;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether both are the same computer, whatever the port and the protocol. */
bool
PeerAddress::IsSameHost(const PeerAddress& address) const
{
	return InAddrSize() != 0 && Family() == address.Family()
		&& memcmp(InAddr(), address.InAddr(), InAddrSize()) == 0;
}
// SPDX-SnippetEnd


AddressResolver::AddressResolver(const char* name)
	:
	fHead(NULL),
	fCurrent(NULL),
	fForcedPort(htons(NFS4_PORT)),
	fForcedProtocol(IPPROTO_TCP)
{
	fStatus = ResolveAddress(name);
}


AddressResolver::~AddressResolver()
{
	if (fHead != NULL)
		freeaddrinfo(fHead);
}


status_t
AddressResolver::ResolveAddress(const char* name)
{
	ASSERT(name != NULL);

	if (fHead != NULL) {
		freeaddrinfo(fHead);
		fHead = NULL;
		fCurrent = NULL;
	}

	// getaddrinfo() is very expensive when called from kernel, so we do not
	// want to call it unless there is no other choice.
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	if (inet_aton(name, &addr.sin_addr) == 1) {
		addr.sin_len = sizeof(addr);
		addr.sin_family = AF_INET;
		addr.sin_port = htons(NFS4_PORT);

		memcpy(&fAddress.fAddress, &addr, sizeof(addr));
		fAddress.fProtocol = IPPROTO_TCP;
		return B_OK;
	}

	status_t result = getaddrinfo(name, NULL, NULL, &fHead);
	fCurrent = fHead;

	return result;
}


void
AddressResolver::ForceProtocol(const char* protocol)
{
	ASSERT(protocol != NULL);

	if (strcmp(protocol, "tcp") == 0)
		fForcedProtocol = IPPROTO_TCP;
	else if (strcmp(protocol, "udp") == 0)
		fForcedProtocol = IPPROTO_UDP;

	fAddress.SetProtocol(protocol);
}


void
AddressResolver::ForcePort(uint16 port)
{
	fForcedPort = htons(port);
	fAddress.SetPort(port);
}


status_t
AddressResolver::GetNextAddress(PeerAddress* address)
{
	ASSERT(address != NULL);

	if (fStatus != B_OK)
		return fStatus;

	if (fHead == NULL) {
		*address = fAddress;
		fStatus = B_NAME_NOT_FOUND;
		return B_OK;
	}

	address->fProtocol = fForcedProtocol;

	while (fCurrent != NULL) {
		if (fCurrent->ai_family == AF_INET) {
			memcpy(&address->fAddress, fCurrent->ai_addr, sizeof(sockaddr_in));
			reinterpret_cast<sockaddr_in*>(&address->fAddress)->sin_port
				= fForcedPort;
		} else if (fCurrent->ai_family == AF_INET6) {
			memcpy(&address->fAddress, fCurrent->ai_addr, sizeof(sockaddr_in6));
			reinterpret_cast<sockaddr_in6*>(&address->fAddress)->sin6_port
				= fForcedPort;
		} else {
			fCurrent = fCurrent->ai_next;
			continue;
		}

		fCurrent = fCurrent->ai_next;
		return B_OK;
	}

	return B_NAME_NOT_FOUND;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
Connection::Connection(const PeerAddress& address)
	:
	ConnectionBase(address),
	fMaxMessageSize(kMaxReplySize)
{
}
// SPDX-SnippetEnd


ConnectionListener::ConnectionListener(const PeerAddress& address)
	:
	ConnectionBase(address)
{
}


ConnectionBase::ConnectionBase(const PeerAddress& address)
	:
	fWaitCancel(create_sem(0, NULL)),
	fSocket(-1),
	fPeerAddress(address)
{
	mutex_init(&fSocketLock, NULL);
}


ConnectionStream::ConnectionStream(const PeerAddress& address)
	:
	Connection(address)
{
}


ConnectionPacket::ConnectionPacket(const PeerAddress& address)
	:
	Connection(address)
{
}


ConnectionBase::~ConnectionBase()
{
	if (fSocket != -1)
		close(fSocket);
	mutex_destroy(&fSocketLock);
	delete_sem(fWaitCancel);
}


status_t
ConnectionBase::GetLocalAddress(PeerAddress* address)
{
	ASSERT(address != NULL);

	address->fProtocol = fPeerAddress.fProtocol;

	socklen_t addressSize = sizeof(address->fAddress);
	return getsockname(fSocket,	(struct sockaddr*)&address->fAddress,
		&addressSize);
}


status_t
ConnectionStream::Send(const void* buffer, uint32 size)
{
	ASSERT(buffer != NULL);

	status_t result;

	uint32* buf = reinterpret_cast<uint32*>(malloc(size + sizeof(uint32)));
	if (buf == NULL)
		return B_NO_MEMORY;
	MemoryDeleter _(buf);

	buf[0] = htonl(size | LAST_FRAGMENT);
	memcpy(buf + 1, buffer, size);

	// More than one threads may send data and ksend is allowed to send partial
	// data. Need a lock here.
	uint32 sent = 0;
	mutex_lock(&fSocketLock);
	do {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		result = send(fSocket, reinterpret_cast<uint8*>(buf) + sent,
			size + sizeof(uint32) - sent, 0);
		// SPDX-SnippetEnd
		sent += result;
	} while (result > 0 && sent < size + sizeof(uint32));
	mutex_unlock(&fSocketLock);
	if (result < 0) {
		result = errno;
		return result;
	} else if (result == 0)
		return B_IO_ERROR;

	return B_OK;
}


status_t
ConnectionPacket::Send(const void* buffer, uint32 size)
{
	ASSERT(buffer != NULL);
	ASSERT(size < 65535);

	// send on DGRAM sockets is atomic. No need to lock.
	status_t result = send(fSocket, buffer,  size, 0);
	if (result < 0)
		return errno;
	return B_OK;
}


status_t
ConnectionStream::Receive(void** _buffer, uint32* _size)
{
	ASSERT(_buffer != NULL);
	ASSERT(_size != NULL);

	status_t result;

	uint32 size = 0;
	void* buffer = NULL;

	uint32 record_size;
	bool last_one = false;

	object_wait_info object[2];
	object[0].object = fWaitCancel;
	object[0].type = B_OBJECT_TYPE_SEMAPHORE;
	object[0].events = B_EVENT_ACQUIRE_SEMAPHORE;

	object[1].object = fSocket;
	object[1].type = B_OBJECT_TYPE_FD;
	object[1].events = B_EVENT_READ;

	do {
		object[0].events = B_EVENT_ACQUIRE_SEMAPHORE;
		object[1].events = B_EVENT_READ;

		result = wait_for_objects(object, 2);
		if (result < B_OK
			|| (object[0].events & B_EVENT_ACQUIRE_SEMAPHORE) != 0) {
			free(buffer);
			return ECONNABORTED;
		} else if ((object[1].events & B_EVENT_READ) == 0)
			continue;

		// There is only one listener thread per connection. No need to lock.
		uint32 received = 0;
		do {
			result = recv(fSocket, ((uint8*)&record_size) + received,
							sizeof(record_size) - received, 0);
			received += result;
		} while (result > 0 && received < sizeof(record_size));
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// ECONNABORTED is only for a connection that is closed on this side.
		if (result < 0) {
			result = errno;
			free(buffer);
			return result;
		} else if (result == 0) {
			free(buffer);
			return ECONNRESET;
		}

		record_size = ntohl(record_size);

		last_one = (record_size & LAST_FRAGMENT) != 0;
		record_size &= LAST_FRAGMENT - 1;

		if (record_size > fMaxMessageSize - size) {
			free(buffer);
			return B_BAD_DATA;
		}

		if (record_size == 0) {
			// a part may be empty, a whole message may not
			if (last_one && size == 0)
				return B_BAD_DATA;
			continue;
		}

		void* ptr = realloc(buffer, size + record_size);
		if (ptr == NULL) {
			// The rest of the message is still to come, so this connection
			// cannot be used any further.
			free(buffer);
			return B_IO_ERROR;
		} else
			buffer = ptr;
		// SPDX-SnippetEnd
		MemoryDeleter bufferDeleter(buffer);

		received = 0;
		do {
			result = recv(fSocket, (uint8*)buffer + size + received,
							record_size - received, 0);
			received += result;
		} while (result > 0 && received < record_size);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (result < 0)
			return errno;
		else if (result == 0)
			return ECONNRESET;
		// SPDX-SnippetEnd

		bufferDeleter.Detach();
		size += record_size;
	} while (!last_one);


	*_buffer = buffer;
	*_size = size;

	return B_OK;
}


status_t
ConnectionPacket::Receive(void** _buffer, uint32* _size)
{
	ASSERT(_buffer != NULL);
	ASSERT(_size != NULL);

	status_t result;
	int32 size = MAX_PACKET_SIZE;
	void* buffer = malloc(size);

	if (buffer == NULL)
		return B_NO_MEMORY;

	object_wait_info object[2];
	object[0].object = fWaitCancel;
	object[0].type = B_OBJECT_TYPE_SEMAPHORE;
	object[0].events = B_EVENT_ACQUIRE_SEMAPHORE;

	object[1].object = fSocket;
	object[1].type = B_OBJECT_TYPE_FD;
	object[1].events = B_EVENT_READ;

	do {
		object[0].events = B_EVENT_ACQUIRE_SEMAPHORE;
		object[1].events = B_EVENT_READ;

		result = wait_for_objects(object, 2);
		if (result < B_OK
			|| (object[0].events & B_EVENT_ACQUIRE_SEMAPHORE) != 0) {
			free(buffer);
			return ECONNABORTED;
		} else if ((object[1].events & B_EVENT_READ) == 0)
			continue;
		break;
	} while (true);

	// There is only one listener thread per connection. No need to lock.
	size = recv(fSocket, buffer, size, 0);
	if (size < 0) {
		result = errno;
		free(buffer);
		return result;
	} else if (size == 0) {
		free(buffer);
		return ECONNABORTED;
	}

	*_buffer = buffer;
	*_size = size;

	return B_OK;
}


Connection*
Connection::CreateObject(const PeerAddress& address)
{
	switch (address.fProtocol) {
		case IPPROTO_TCP:
			return new(std::nothrow) ConnectionStream(address);
		case IPPROTO_UDP:
			return new(std::nothrow) ConnectionPacket(address);
		default:
			return NULL;
	}
}


status_t
Connection::Connect(Connection **_connection, const PeerAddress& address)
{
	ASSERT(_connection != NULL);

	Connection* conn = CreateObject(address);
	if (conn == NULL)
		return B_NO_MEMORY;

	status_t result;
	if (conn->fWaitCancel < B_OK) {
		result = conn->fWaitCancel;
		delete conn;
		return result;
	}

	result = conn->Connect();
	if (result != B_OK) {
		delete conn;
		return result;
	}

	*_connection = conn;

	return B_OK;
}


status_t
Connection::SetTo(Connection **_connection, int socket,
	const PeerAddress& address)
{
	ASSERT(_connection != NULL);
	ASSERT(socket != -1);

	Connection* conn = CreateObject(address);
	if (conn == NULL)
		return B_NO_MEMORY;

	status_t result;
	if (conn->fWaitCancel < B_OK) {
		result = conn->fWaitCancel;
		delete conn;
		return result;
	}

	conn->fSocket = socket;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	conn->fMaxMessageSize = kMaxCallbackSize;
	// SPDX-SnippetEnd

	*_connection = conn;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Many servers only accept a port below 1024. One that was used for the same
	server a moment ago can still be closing: bind() accepts it, and connect()
	then says that the address is in use.
*/
status_t
Connection::Connect()
{
	int type;
	switch (fPeerAddress.fProtocol) {
		case IPPROTO_TCP:
			type = SOCK_STREAM;
			break;
		case IPPROTO_UDP:
			type = SOCK_DGRAM;
			break;
		default:
			return B_BAD_VALUE;
	}

	status_t result = B_ERROR;
	for (int32 triesLeft = 20; triesLeft > 0; triesLeft--) {
		// a socket keeps its port, so each try needs a new one
		fSocket = socket(fPeerAddress.Family(), type, fPeerAddress.fProtocol);
		if (fSocket < 0) {
			fSocket = -1;
			return errno;
		}

		// the last time any port will do
		uint16 port = 0;
		if (triesLeft > 1) {
			port = NFS_MIN_PORT
				+ get_random<uint16>() % (IPPORT_RESERVED - NFS_MIN_PORT);
		}

		PeerAddress address(fPeerAddress.Family());
		address.SetPort(port);
		bool bound = bind(fSocket, (sockaddr*)&address.fAddress,
			address.AddressSize()) == 0;
		if (bound && connect(fSocket, (sockaddr*)&fPeerAddress.fAddress,
				fPeerAddress.AddressSize()) == 0) {
			return B_OK;
		}

		result = errno;
		// Not only for the next try: Reconnect() and the destructor close
		// fSocket too, and the number can belong to another file by then.
		close(fSocket);
		fSocket = -1;

		if (bound && result != EADDRINUSE)
			break;
	}

	return result;
}
// SPDX-SnippetEnd


status_t
Connection::Reconnect()
{
	release_sem(fWaitCancel);
	close(fSocket);
	acquire_sem(fWaitCancel);
	return Connect();
}


void
ConnectionBase::Disconnect()
{
	release_sem(fWaitCancel);

	close(fSocket);
	fSocket = -1;
}


status_t
ConnectionListener::Listen(ConnectionListener** listener, int networkFamily,
	uint16 port)
{
	ASSERT(listener != NULL);
	ASSERT(networkFamily == AF_INET || networkFamily == AF_INET6);

	int sock = socket(networkFamily, SOCK_STREAM, IPPROTO_TCP);
	if (sock < 0)
		return errno;

	PeerAddress address(networkFamily);
	address.SetPort(port);
	address.fProtocol = IPPROTO_TCP;

	status_t result = bind(sock, (sockaddr*)&address.fAddress,
		address.AddressSize());
	if (result != B_OK) {
		close(sock);
		return errno;
	}

	if (listen(sock, 5) != B_OK) {
		close(sock);
		return errno;
	}

	*listener = new(std::nothrow) ConnectionListener(address);
	if (*listener == NULL) {
		close(sock);
		return B_NO_MEMORY;
	}

	if ((*listener)->fWaitCancel < B_OK) {
		result = (*listener)->fWaitCancel;
		close(sock);
		delete *listener;
		return result;
	}

	(*listener)->fSocket = sock;

	return B_OK;
}


status_t
ConnectionListener::AcceptConnection(Connection** connection)
{
	ASSERT(connection != NULL);

	object_wait_info object[2];
	object[0].object = fWaitCancel;
	object[0].type = B_OBJECT_TYPE_SEMAPHORE;
	object[0].events = B_EVENT_ACQUIRE_SEMAPHORE;

	object[1].object = fSocket;
	object[1].type = B_OBJECT_TYPE_FD;
	object[1].events = B_EVENT_READ;

	do {
		object[0].events = B_EVENT_ACQUIRE_SEMAPHORE;
		object[1].events = B_EVENT_READ;

		status_t result = wait_for_objects(object, 2);
		if (result < B_OK
			|| (object[0].events & B_EVENT_ACQUIRE_SEMAPHORE) != 0) {
			return ECONNABORTED;
		} else if ((object[1].events & B_EVENT_READ) == 0)
			continue;
		break;
	} while (true);

	sockaddr_storage addr;
	socklen_t length = sizeof(addr);
	int sock = accept(fSocket, reinterpret_cast<sockaddr*>(&addr), &length);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (sock < 0) {
		// the other side may already be gone, that does not end the listener
		return errno == ECONNABORTED ? ECONNRESET : errno;
	}

	PeerAddress address;
	// SPDX-SnippetEnd
	address.fProtocol = IPPROTO_TCP;
	address.fAddress = addr;

	status_t result = Connection::SetTo(connection, sock, address);
	if (result != B_OK) {
		close(sock);
		return result;
	}

	return B_OK;
}

