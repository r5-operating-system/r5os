/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The Haiku L2CAP address types (headers/os/bluetooth), field for field,
 * for the host test of l2cap_peer.h (scripts/test-l2cap-peer.sh).
 */
#ifndef _BT_HOST_BTL2CAP_H
#define _BT_HOST_BTL2CAP_H

#include <stdint.h>

typedef uint8_t uint8;
typedef uint16_t uint16;

typedef struct {
	uint8 b[6];
} __attribute__((packed)) bdaddr_t;

struct sockaddr_l2cap {
	uint8		l2cap_len;
	uint8		l2cap_family;
	uint16		l2cap_psm;
	bdaddr_t	l2cap_bdaddr;
};

#endif
