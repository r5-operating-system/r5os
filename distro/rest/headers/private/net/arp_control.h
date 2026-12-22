/*
 * Copyright 2006, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef ARP_CONTROL_H
#define ARP_CONTROL_H


#include <ethernet.h>

#include <netinet/in.h>


// ARP flags
#define ARP_FLAG_LOCAL		0x01
#define ARP_FLAG_REJECT		0x02
#define ARP_FLAG_PERMANENT	0x04
#define ARP_FLAG_PUBLISH	0x08
#define ARP_FLAG_VALID		0x10


// generic syscall interface
#define ARP_SYSCALLS "network/arp"

#define ARP_SET_ENTRY		1
#define ARP_GET_ENTRY		2
#define ARP_GET_ENTRIES		3
#define ARP_DELETE_ENTRY	4
#define ARP_FLUSH_ENTRIES	5
#define ARP_IGNORE_REPLIES	6
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Probe an IPv4 address before using it (RFC 3927 section 2.2.1): send
// three ARP probes on the device whose index is in "cookie", from 0.0.0.0
// for "address". B_OK if nobody answered, then the address is announced
// twice. B_NAME_IN_USE if another host uses or probes it. Root only.
#define ARP_PROBE_ADDRESS	7
	// B_NAME_IN_USE once another host has claimed the link-local address
	// "address" on device "cookie" and did not give in (RFC 3927, 2.5)
#define ARP_CHECK_CONFLICT	8
// SPDX-SnippetEnd

struct arp_control {
	in_addr_t	address;
	uint8		ethernet_address[ETHER_ADDRESS_LENGTH];
	uint32		flags;
	uint32		cookie;
};

#endif	// ARP_CONTROL_H
