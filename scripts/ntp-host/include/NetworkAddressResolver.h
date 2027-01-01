// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef NTP_HOST_NETWORK_ADDRESS_RESOLVER_H
#define NTP_HOST_NETWORK_ADDRESS_RESOLVER_H

#include <NetworkAddress.h>

extern int gServerPort;

// Every name is the test's own server on this computer.
struct BNetworkAddressResolver {
	BNetworkAddressResolver(const char*, uint16) {}
	status_t InitCheck() const { return B_OK; }
	status_t GetNextAddress(uint32* cookie, BNetworkAddress& address)
	{
		if ((*cookie)++ > 0)
			return B_ERROR;
		address.fAddress = sockaddr_in();
		address.fAddress.sin_family = AF_INET;
		address.fAddress.sin_port = htons(gServerPort);
		address.fAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		return B_OK;
	}
};

#endif
