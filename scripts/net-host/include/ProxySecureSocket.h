/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md).
#ifndef _PROXY_SECURE_SOCKET_H
#define _PROXY_SECURE_SOCKET_H


#include <SecureSocket.h>


class BProxySecureSocket : public BSecureSocket {
public:
								BProxySecureSocket(
									const BNetworkAddress& proxy) {}

			status_t			ConnectToHost(const char*, uint16)
									{ return B_NOT_SUPPORTED; }
};


#endif	// _PROXY_SECURE_SOCKET_H
