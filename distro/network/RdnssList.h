/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The DNS servers that routers announce, each for as long as its router says
 * (RFC 8106 section 5.1 and 5.3): 0 takes it back, 0xffffffff is for good.
 *
 * No system calls, so scripts/test-rdnss-list.cpp tests it on any computer.
 */
#ifndef R5_RDNSS_LIST_H
#define R5_RDNSS_LIST_H


#include <netinet/in.h>
#include <stdint.h>
#include <string.h>


/*!	Whether an address from a router or a DHCPv6 server can be a DNS server.
	Link-local ones can: NetServer adds the interface zone before it writes
	them to resolv.conf.
*/
static inline bool
r5_valid_dns_address(const in6_addr& address)
{
	return !IN6_IS_ADDR_UNSPECIFIED(&address)
		&& !IN6_IS_ADDR_LOOPBACK(&address)
		&& !IN6_IS_ADDR_MULTICAST(&address)
		&& !IN6_IS_ADDR_V4MAPPED(&address)
		&& !IN6_IS_ADDR_V4COMPAT(&address);
}


class RdnssList {
public:
	static const int kMaxServers = 8;
	static const uint32_t kInfinite = 0xffffffff;

	enum Change {
		kIgnored,
		kListed,
		kWithdrawn
	};

	RdnssList()
		:
		fServers(),
		fCount(0)
	{
	}

	// kListed when the server is in the list now, kWithdrawn when it was in
	// there and is not any more.
	Change Update(const in6_addr& address, uint32_t lifetime, int64_t now)
	{
		int at = 0;
		while (at < fCount
			&& memcmp(&fServers[at].address, &address, sizeof(address)) != 0)
			at++;
		if (lifetime == 0) {
			if (at == fCount)
				return kIgnored;
			_RemoveAt(at);
			return kWithdrawn;
		}
		if (!r5_valid_dns_address(address))
			return kIgnored;
		if (at == fCount) {
			if (fCount == kMaxServers)
				return kIgnored;
			fServers[fCount++].address = address;
		}
		fServers[at].until = lifetime == kInfinite
			? 0 : now + (int64_t)lifetime * 1000000;
		return kListed;
	}

	// Takes one server whose time is over out of the list; false when there
	// is none (left).
	bool NextExpired(int64_t now, in6_addr& address)
	{
		for (int i = 0; i < fCount; i++) {
			if (fServers[i].until != 0 && now >= fServers[i].until) {
				address = fServers[i].address;
				_RemoveAt(i);
				return true;
			}
		}
		return false;
	}

	int CountServers() const
	{
		return fCount;
	}

	const in6_addr& ServerAt(int index) const
	{
		return fServers[index].address;
	}

private:
	struct Server {
		in6_addr	address;
		int64_t		until;
			// 0 for good
	};

	void _RemoveAt(int index)
	{
		for (int i = index; i + 1 < fCount; i++)
			fServers[i] = fServers[i + 1];
		fCount--;
	}

	Server	fServers[kMaxServers];
	int		fCount;
};


#endif	// R5_RDNSS_LIST_H
