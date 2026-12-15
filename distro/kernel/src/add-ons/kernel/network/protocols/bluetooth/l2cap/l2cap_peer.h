/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The peer address of a Classic L2CAP channel that the other device opened.
 * accept() copies peer.ss_len bytes of the accepted socket's peer
 * (net_socket.cpp, socket_accept()), so the address is only seen when its
 * length and family are filled in too, not only its bdaddr. Kept apart from
 * L2capEndpoint.cpp so that scripts/test-l2cap-peer.sh can check it on the
 * build host.
 */
#ifndef _L2CAP_PEER_H
#define _L2CAP_PEER_H


#include <string.h>
#include <sys/socket.h>

#include <bluetooth/L2CAP/btL2CAP.h>


// psm in the byte order of sockaddr_l2cap: little endian, as programs give
// it to bind() and connect() (B_HOST_TO_LENDIAN_INT16() in HIDHost.cpp).
// l2cap_signal.cpp hands the endpoint the host-order value; the caller
// converts it with htole16().
static inline void
l2cap_set_peer(struct sockaddr_l2cap* peer, const bdaddr_t& address,
	uint16 psm)
{
	memset(peer, 0, sizeof(*peer));
	peer->l2cap_len = sizeof(*peer);
	peer->l2cap_family = AF_BLUETOOTH;
	peer->l2cap_psm = psm;
	peer->l2cap_bdaddr = address;
}


#endif	// _L2CAP_PEER_H
