/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md): no TLS. The name
// "badcert.example" has a certificate that is refused.
#ifndef _SECURE_SOCKET_H
#define _SECURE_SOCKET_H


#include <Certificate.h>
#include <Socket.h>


class BSecureSocket : public BSocket {
public:
	virtual	status_t			Connect(const BNetworkAddress& peer,
									bigtime_t timeout = B_INFINITE_TIMEOUT);
	virtual	bool				CertificateVerificationFailed(
									BCertificate& certificate,
									const char* message);
};


#endif	// _SECURE_SOCKET_H
