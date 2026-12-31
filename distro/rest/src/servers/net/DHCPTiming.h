/*
 * SPDX-FileCopyrightText: 2006-2010 Haiku, Inc. (enum dhcp_state)
 * SPDX-FileCopyrightText: 2026 Alan Shearer
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DHCP_TIMING_H
#define DHCP_TIMING_H


// How long DHCPClient waits for an answer, and what it does when none came.
// Apart from the client, so that scripts/test-dhcp-timing.cpp can run it on a
// PC. Times are in microseconds. The rules are from RenkuOS 32bf4413c8.


#include <stdint.h>

#include <algorithm>


enum dhcp_state {
	INIT,
	SELECTING,
	INIT_REBOOT,
	REBOOTING,
	REQUESTING,
	BOUND,
	RENEWING,
	REBINDING,
};


static const int64_t kDHCPFirstTimeout = 250000;
static const int64_t kDHCPMaxTimeout = 64 * 1000000LL;
// After a DISCOVER round without an answer, try again this much later.
static const int64_t kDHCPFailedRetryDelay = 10 * 1000000LL;


/*!	The next time to wait, after the message was sent \a tries times. \a
	remaining is what is left of the time for \a state.
*/
static inline int64_t
dhcp_next_timeout(int64_t timeout, int tries, dhcp_state state,
	int64_t remaining)
{
	const int kMaxRetries = 5;
	if (tries <= kMaxRetries)
		timeout *= 2;
	else if (state == RENEWING || state == REBINDING) {
		// There still is an address: RFC 2131, section 4.4.5 asks for half
		// of the remaining time, but at least 60 seconds.
		timeout = std::max(remaining / 2 + 1, (int64_t)60 * 1000000);
	} else {
		// Keep doubling (section 4.1), but start over when the time for this
		// state is up.
		timeout = std::min(timeout * 2, remaining + 1);
	}
	return std::min(timeout, kDHCPMaxTimeout);
}


/*!	The state after the time for \a state is up. Only a client that is renewing
	its lease has an address to rebind.
*/
static inline dhcp_state
dhcp_state_after_timeout(dhcp_state state)
{
	return state == RENEWING ? REBINDING : INIT;
}


#endif	// DHCP_TIMING_H
