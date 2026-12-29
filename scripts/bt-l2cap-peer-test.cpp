/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of l2cap_peer.h, built by scripts/test-l2cap-peer.sh with
 * AddressSanitizer and UBSan. It runs the copy that socket_accept()
 * (network/stack/net_socket.cpp) makes of an accepted socket's peer, and
 * the check bluetooth_server's HID host makes of the result:
 *
 * - the old way, only the bdaddr set on a peer whose length is 0, hands
 *   the program no address (G4 of #5516: a DualSense refused as "not
 *   paired");
 * - l2cap_set_peer() on the child at the Connection Request hands the
 *   whole address, its length, family and PSM;
 * - a channel opened before Connection Complete (no address yet) gets it
 *   in Accept(), and keeps its PSM.
 *
 * It checks l2cap_set_peer() and the copy rule only; that the kernel calls
 * it for a channel a device opens is shown on hardware (QEMU has no radio).
 *
 * Prints "l2cap_peer_test: ok" on success.
 */


#include <endian.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

#include "l2cap_peer.h"


// The copied btL2CAP.h has Haiku's layout (test-l2cap-peer.sh also compares
// its fields with the real header when the Haiku tree is there).
static_assert(sizeof(sockaddr_l2cap) == 10, "sockaddr_l2cap size");
static_assert(offsetof(sockaddr_l2cap, l2cap_len) == 0, "l2cap_len");
static_assert(offsetof(sockaddr_l2cap, l2cap_family) == 1, "l2cap_family");
static_assert(offsetof(sockaddr_l2cap, l2cap_psm) == 2, "l2cap_psm");
static_assert(offsetof(sockaddr_l2cap, l2cap_bdaddr) == 4, "l2cap_bdaddr");


// The start of Haiku's struct sockaddr_storage: a length byte, then the
// family. Linux has no ss_len, so it is spelled out here.
struct haiku_storage {
	uint8	ss_len;
	uint8	ss_family;
	uint8	data[126];
};


static int gFailures = 0;


static void
check(bool condition, const char* what)
{
	if (!condition) {
		fprintf(stderr, "l2cap_peer_test: FAILED %s\n", what);
		gFailures++;
	}
}


// socket_accept(): memcpy(address, &accepted->peer, min(*_addressLength,
// min(peer.ss_len, sizeof(sockaddr_storage)))), then *_addressLength =
// peer.ss_len.
static socklen_t
accept_copy(const haiku_storage& peer, sockaddr_l2cap* address)
{
	socklen_t length = sizeof(*address);
	size_t copy = length;
	if (peer.ss_len < copy)
		copy = peer.ss_len;
	memcpy(address, &peer, copy);
	return peer.ss_len;
}


// HIDHost::_Listen(): the address a channel may be checked by.
static bool
has_address(const sockaddr_l2cap& peer, socklen_t length)
{
	static const bdaddr_t kNoAddress = {{0, 0, 0, 0, 0, 0}};
	return length >= (socklen_t)sizeof(peer)
		&& peer.l2cap_family == AF_BLUETOOTH
		&& memcmp(&peer.l2cap_bdaddr, &kNoAddress, sizeof(bdaddr_t)) != 0;
}


int
main()
{
	static const bdaddr_t kDevice = {{0x63, 0xe1, 0x12, 0x34, 0x56, 0x78}};
	static const bdaddr_t kNoAddress = {{0, 0, 0, 0, 0, 0}};

	// The old way: a child spawned from the listener (peer length 0), and
	// Accept() set only the bdaddr.
	{
		haiku_storage child;
		memset(&child, 0, sizeof(child));
		((sockaddr_l2cap*)&child)->l2cap_bdaddr = kDevice;

		sockaddr_l2cap seen;
		memset(&seen, 0, sizeof(seen));
		socklen_t length = accept_copy(child, &seen);
		check(length == 0, "old: the length stays 0");
		check(!has_address(seen, length),
			"old: the program sees no address (the G4 refusal)");
	}

	// Now: the child gets the whole address at the Connection Request.
	{
		haiku_storage child;
		memset(&child, 0, sizeof(child));
		l2cap_set_peer((sockaddr_l2cap*)&child, kDevice, htole16(0x0011));

		sockaddr_l2cap seen;
		memset(&seen, 0, sizeof(seen));
		socklen_t length = accept_copy(child, &seen);
		check(length == sizeof(sockaddr_l2cap), "new: length");
		check(seen.l2cap_len == sizeof(sockaddr_l2cap), "new: l2cap_len");
		check(seen.l2cap_family == AF_BLUETOOTH, "new: family");
		check(le16toh(seen.l2cap_psm) == 0x0011, "new: PSM, little endian");
		check(memcmp(&seen.l2cap_bdaddr, &kDevice, sizeof(bdaddr_t)) == 0,
			"new: address");
		check(has_address(seen, length), "new: the program sees the device");
	}

	// A channel opened before Connection Complete was handled: no address
	// at the request, the connection's address in Accept(), PSM kept.
	{
		haiku_storage child;
		memset(&child, 0, sizeof(child));
		sockaddr_l2cap* peer = (sockaddr_l2cap*)&child;
		l2cap_set_peer(peer, kNoAddress, htole16(0x0013));
		check(memcmp(&peer->l2cap_bdaddr, &kNoAddress, sizeof(bdaddr_t)) == 0,
			"early: no address yet");
		l2cap_set_peer(peer, kDevice, peer->l2cap_psm);

		sockaddr_l2cap seen;
		memset(&seen, 0, sizeof(seen));
		socklen_t length = accept_copy(child, &seen);
		check(le16toh(seen.l2cap_psm) == 0x0013, "early: PSM kept");
		check(has_address(seen, length), "early: the program sees the device");
	}

	// Nothing past the address is written.
	{
		haiku_storage child;
		memset(&child, 0xaa, sizeof(child));
		l2cap_set_peer((sockaddr_l2cap*)&child, kDevice, 0x0011);
		check(child.data[sizeof(sockaddr_l2cap) - 2] == 0xaa,
			"the bytes after the address are left alone");
	}

	if (gFailures != 0) {
		printf("l2cap_peer_test: FAIL (%d)\n", gFailures);
		return 1;
	}
	printf("l2cap_peer_test: ok\n");
	return 0;
}
