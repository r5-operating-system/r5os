/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include "SupportDefs.h"
#include <netinet/in.h>
#include <string.h>
#define B_UNCONFIGURED_ADDRESS_FAMILIES 1
class BNetworkAddress {
public:
	in6_addr addr; uint8 link[6]; int linkLength;
	BNetworkAddress() : linkLength(0) { memset(&addr, 0, sizeof(addr)); }
	BNetworkAddress(const in6_addr& a, uint16) : linkLength(0) { addr = a; }
	BNetworkAddress(int, const char*, uint16, uint32) : linkLength(0) { memset(&addr, 0, sizeof(addr)); }
	const uint8* LinkLevelAddress() const { return link; }
	int LinkLevelAddressLength() const { return linkLength; }
};
