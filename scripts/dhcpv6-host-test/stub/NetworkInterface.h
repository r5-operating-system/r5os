/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include "NetworkAddress.h"
#include <vector>
#define IFAF_TENTATIVE 0x02
class BNetworkInterfaceAddress {
public:
	BNetworkAddress address, mask; uint32 flags = 0;
	void SetAddress(const BNetworkAddress& a) { address = a; }
	void SetMask(const BNetworkAddress& m) { mask = m; }
	void SetFlags(uint32 f) { flags = f; }
};
extern std::vector<in6_addr> gAdded;
extern int gRemoved;
class BNetworkInterface {
public:
	BNetworkInterface(const char*) {}
	uint32 Index() const { return 2; }
	status_t GetHardwareAddress(BNetworkAddress& a) {
		const uint8 mac[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
		memcpy(a.link, mac, 6); a.linkLength = 6; return B_OK; }
	status_t AddAddress(const BNetworkInterfaceAddress& s) { gAdded.push_back(s.address.addr); return B_OK; }
	status_t SetAddress(const BNetworkInterfaceAddress&) { return B_OK; }
	status_t RemoveAddress(const BNetworkAddress&) { gRemoved++; return B_OK; }
};
