/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Host test of the times of the DHCP client (#6507): no long silence while the
	computer has no address, and few messages while it has one. Run by
	scripts/quality/host-tests.py --only scripts.
*/


#include "DHCPTiming.h"

#include <stdio.h>


static const double kSecond = 1000000;
static int sFailed = 0;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		sFailed++;
}


struct Round {
	int		sent;
	int64_t	longest;
	int64_t	end;
};


/*!	One round without any answer, as DHCPClient::_StateTransition() runs it. */
static Round
run(dhcp_state state, int64_t time)
{
	Round round = { 0, 0, 0 };
	int64_t timeout = kDHCPFirstTimeout;
	int tries = 0;
	for (;;) {
		round.sent++;
		round.longest = std::max(round.longest, timeout);
		round.end += timeout;
		if (round.end > time)
			return round;
		timeout = dhcp_next_timeout(timeout, ++tries, state, time - round.end);
	}
}


int
main()
{
	for (dhcp_state state : { SELECTING, REQUESTING }) {
		const Round round = run(state, kDHCPMaxTimeout);
		printf("without an address: %d messages, at most %.2f s apart, over "
			"after %.2f s\n", round.sent, round.longest / kSecond,
			round.end / kSecond);
		check(round.longest <= 32 * kSecond, "never silent for a minute");
		check(round.end <= 65 * kSecond, "starts over after 64 seconds");
		check(round.sent <= 10, "does not flood the network");
	}

	const Round renewing = run(RENEWING, 3600 * kSecond);
	printf("with an address: %d messages in an hour\n", renewing.sent);
	check(renewing.sent <= 66, "a renewal asks once a minute at most");
	check(dhcp_next_timeout(8 * kSecond, 6, REBINDING, 20 * kSecond)
		== 60 * kSecond, "a renewal waits at least 60 seconds");

	check(dhcp_state_after_timeout(RENEWING) == REBINDING,
		"RENEWING goes to REBINDING");
	for (dhcp_state state : { SELECTING, REQUESTING, REBOOTING, REBINDING }) {
		check(dhcp_state_after_timeout(state) == INIT,
			"all others start over with DISCOVER");
	}
	check(kDHCPFailedRetryDelay <= 10 * kSecond, "a new round follows soon");

	printf("test-dhcp-timing: %s\n", sFailed == 0 ? "ok" : "FAILED");
	return sFailed == 0 ? 0 : 1;
}
