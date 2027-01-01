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
};


#endif	// _PROXY_SECURE_SOCKET_H
