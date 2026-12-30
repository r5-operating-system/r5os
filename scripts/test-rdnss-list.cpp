/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of distro/network/RdnssList.h (#6513).
 */


#include <arpa/inet.h>
#include <stdio.h>

#include "RdnssList.h"


static int sFailures = 0;


static void
check(bool ok, const char* what)
{
	if (!ok) {
		printf("FAILED: %s\n", what);
		sFailures++;
	}
}


static in6_addr
address(const char* text)
{
	in6_addr result;
	check(inet_pton(AF_INET6, text, &result) == 1, text);
	return result;
}


int
main()
{
	const in6_addr one = address("2001:db8::1");
	const in6_addr two = address("fe80::2");
	in6_addr gone;

	RdnssList list;
	check(list.Update(one, 0, 0) == RdnssList::kIgnored,
		"taking back an unknown server");
	const char* bad[] = { "::", "::1", "ff02::1", "::ffff:192.0.2.1",
		"::192.0.2.1" };
	for (const char* text : bad) {
		check(list.Update(address(text), 600, 0) == RdnssList::kIgnored,
			text);
	}
	check(list.CountServers() == 0, "nothing listed");

	check(list.Update(one, 600, 0) == RdnssList::kListed, "listed");
	check(list.Update(two, RdnssList::kInfinite, 0) == RdnssList::kListed,
		"listed for good");
	check(!list.NextExpired(599999999, gone), "not before its time");
	check(list.Update(one, 600, 300000000) == RdnssList::kListed, "again");
	check(list.CountServers() == 2, "one entry for one server");
	check(!list.NextExpired(600000000, gone), "the new time counts");
	check(list.NextExpired(900000000, gone)
		&& memcmp(&gone, &one, sizeof(one)) == 0, "over");
	check(!list.NextExpired(INT64_MAX, gone), "for good is for good");
	check(list.Update(two, 0, 0) == RdnssList::kWithdrawn, "taken back");
	check(list.CountServers() == 0, "empty again");

	char text[32];
	for (int i = 1; i <= 9; i++) {
		snprintf(text, sizeof(text), "2001:db8::%d", i);
		check(list.Update(address(text), 0xfffffffe, 0)
			== (i <= RdnssList::kMaxServers
				? RdnssList::kListed : RdnssList::kIgnored), "full");
	}
	check(list.Update(address("2001:db8::3"), 0, 0) == RdnssList::kWithdrawn
		&& list.CountServers() == 7, "one out of the middle");
	check(memcmp(&list.ServerAt(2), &list.ServerAt(3), 16) != 0
		&& list.ServerAt(2).s6_addr[15] == 4, "the others stay in order");

	if (sFailures == 0)
		printf("rdnss list: all ok\n");
	return sFailures == 0 ? 0 : 1;
}
