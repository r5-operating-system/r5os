/*
 * Copyright 2015, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _PROXY_SECURE_SOCKET_H
#define _PROXY_SECURE_SOCKET_H


#include <SecureSocket.h>


class BProxySecureSocket : public BSecureSocket {
public:
								BProxySecureSocket(const BNetworkAddress& proxy);
								BProxySecureSocket(const BNetworkAddress& proxy,
									const BNetworkAddress& peer,
									bigtime_t timeout = B_INFINITE_TIMEOUT);
	virtual						~BProxySecureSocket();

	// BSocket implementation

	virtual	status_t			Connect(const BNetworkAddress& peer,
									bigtime_t timeout = B_INFINITE_TIMEOUT);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The proxy looks up the name of the host. This computer may not be able to.
			status_t			ConnectToHost(const char* hostName, uint16 port,
									bigtime_t timeout = B_INFINITE_TIMEOUT);
// SPDX-SnippetEnd

private:
	const BNetworkAddress		fProxyAddress;
};


#endif	// _PROXY_SECURE_SOCKET_H

