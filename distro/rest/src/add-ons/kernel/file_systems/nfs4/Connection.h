/*
 * Copyright 2012-2013 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef CONNECTION_H
#define CONNECTION_H


#include <netinet/in.h>

#include <lock.h>
#include <SupportDefs.h>


struct PeerAddress {
			sockaddr_storage	fAddress;
			int					fProtocol;

			bool				operator==(const PeerAddress& address);
			bool				operator<(const PeerAddress& address);

			PeerAddress&		operator=(const PeerAddress& address);

								PeerAddress();
								PeerAddress(int networkFamily);

	inline	int					Family() const;

			const char*			ProtocolString() const;
			void				SetProtocol(const char* protocol);

			char*				UniversalAddress() const;

			socklen_t			AddressSize() const;

			void				SetPort(uint16 port);
			uint16				Port() const;

			const void*			InAddr() const;
			size_t				InAddrSize() const;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool				IsSameHost(const PeerAddress& address) const;
			// SPDX-SnippetEnd
};


inline int
PeerAddress::Family() const
{
	return fAddress.ss_family;
}


struct addrinfo;

class AddressResolver {
public:
								AddressResolver(const char* name);
								~AddressResolver();

			status_t			GetNextAddress(PeerAddress* address);

			void				ForceProtocol(const char* protocol);
			void				ForcePort(uint16 port);

protected:
			status_t			ResolveAddress(const char* name);

private:
			addrinfo*			fHead;
			addrinfo*			fCurrent;

			PeerAddress			fAddress;

			uint16				fForcedPort;
			int					fForcedProtocol;

			status_t			fStatus;
};

class ConnectionBase {
public:
								ConnectionBase(const PeerAddress& address);
	virtual						~ConnectionBase();

			status_t			GetLocalAddress(PeerAddress* address);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inline	const PeerAddress&	PeerID() const;
	// SPDX-SnippetEnd

			void				Disconnect();

protected:
			sem_id				fWaitCancel;
			int					fSocket;
			mutex				fSocketLock;

			const PeerAddress	fPeerAddress;
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
inline const PeerAddress&
ConnectionBase::PeerID() const
{
	return fPeerAddress;
}
// SPDX-SnippetEnd


class Connection : public ConnectionBase {
public:
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The largest read or write that is asked for in one go, and what a message
	// may take in memory: a reply holds one read at most, a callback only a few
	// file handles.
	static	const uint32		kMaxIOSize = 4 * 1024 * 1024;
	static	const uint32		kMaxReplySize = kMaxIOSize + 64 * 1024;
	static	const uint32		kMaxCallbackSize = 64 * 1024;
	// SPDX-SnippetEnd

	static	status_t			Connect(Connection **connection,
									const PeerAddress& address);
	static	status_t			SetTo(Connection **connection, int socket,
									const PeerAddress& address);

	virtual	status_t			Send(const void* buffer, uint32 size) = 0;
	virtual	status_t			Receive(void** buffer, uint32* size) = 0;

			status_t			Reconnect();

protected:
	static	Connection*			CreateObject(const PeerAddress& address);

								Connection(const PeerAddress& address);
			status_t			Connect();

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			uint32				fMaxMessageSize;
			// SPDX-SnippetEnd
};

class ConnectionStream : public Connection {
public:
								ConnectionStream(const PeerAddress& address);

	virtual	status_t			Send(const void* buffer, uint32 size);
	virtual	status_t			Receive(void** buffer, uint32* size);
};

class ConnectionPacket : public Connection {
public:
								ConnectionPacket(const PeerAddress& address);

	virtual	status_t			Send(const void* buffer, uint32 size);
	virtual	status_t			Receive(void** buffer, uint32* size);
};

class ConnectionListener : public ConnectionBase {
public:
	static	status_t	Listen(ConnectionListener** listener, int networkFamily,
							uint16 port = 0);

			status_t	AcceptConnection(Connection** connection);

protected:
						ConnectionListener(const PeerAddress& address);
};

#endif	// CONNECTION_H

