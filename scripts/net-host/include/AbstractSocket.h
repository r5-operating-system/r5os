/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md).
#ifndef _ABSTRACT_SOCKET_H
#define _ABSTRACT_SOCKET_H


#include <DataIO.h>
#include <NetworkAddress.h>
#include <OS.h>


class BAbstractSocket : public BDataIO {
public:
								BAbstractSocket();
	virtual						~BAbstractSocket();

	virtual	status_t			Connect(const BNetworkAddress& peer,
									bigtime_t timeout = B_INFINITE_TIMEOUT);
	virtual	void				Disconnect();
	virtual	status_t			SetTimeout(bigtime_t timeout);

	virtual ssize_t				Read(void* buffer, size_t size);
	virtual ssize_t				Write(const void* buffer, size_t size);

private:
			int					fSocket;
			bigtime_t			fTimeout;
};


#endif	// _ABSTRACT_SOCKET_H
