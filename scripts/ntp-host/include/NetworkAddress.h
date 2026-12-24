// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef NTP_HOST_NETWORK_ADDRESS_H
#define NTP_HOST_NETWORK_ADDRESS_H

#include <OS.h>

struct BNetworkAddress {
	sockaddr_in fAddress;
	const sockaddr& SockAddr() const { return (const sockaddr&)fAddress; }
	sockaddr& SockAddr() { return (sockaddr&)fAddress; }
	socklen_t Length() const { return sizeof(fAddress); }
};

#endif
