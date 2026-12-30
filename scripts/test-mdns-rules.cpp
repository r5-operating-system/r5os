/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of distro/zeroconf/MdnsNames.h and MdnsPacing.h (#6513).
 */


#include <stdio.h>
#include <string.h>

#include "MdnsNames.h"
#include "MdnsPacing.h"


static int sFailures = 0;


static void
check(bool ok, const char* what)
{
	if (!ok) {
		printf("FAILED: %s\n", what);
		sFailures++;
	}
}


int
main()
{
	const char* goodHosts[] = { "printer.local", "BRN30-05_A.local.",
		"b\xc3\xbcro.local" };
	for (const char* host : goodHosts)
		check(r5_mdns_host_ok(host) != 0, host);
	const char* badHosts[] = { "", ".local", "a..local", "-x.local",
		"a b.local", "a@b.local", "a/b.local", "a:80.local", "a?b", "a#b",
		"a\\.b", "a%41", "a\nb", "[::1]" };
	for (const char* host : badHosts)
		check(r5_mdns_host_ok(host) == 0, host);

	const char* goodPaths[] = { "", "ipp/print", "/ipp/print",
		"printers/My%20Printer", "ipp/v1.2/..print", "ipp/port1" };
	for (const char* path : goodPaths)
		check(r5_mdns_path_ok(path) != 0, path);
	const char* badPaths[] = { "..", "../admin", "ipp/../admin", "ipp/..",
		"ipp/%2e%2E/admin", "a%2f..%2fb", "a b", "a?b", "a#b", "a@b", "a\\b",
		"a%", "a%4", "a%zz", "a%0d%0aX", "a\r\nX", "a\x7f" };
	for (const char* path : badPaths)
		check(r5_mdns_path_ok(path) == 0, path);

	check(r5_mdns_text_ok("My queue") != 0, "queue with a space");
	check(r5_mdns_text_ok("a\nb") == 0, "queue with a line end");

	// A question gets its answer at once, also right after the start.
	MdnsPacing pacing;
	check(!pacing.Take(5), "nothing asked, nothing sent");
	check(pacing.WaitTime(5, 1000) == 1000, "nothing owed, longest wait");
	pacing.Ask();
	check(pacing.WaitTime(5, 1000) == 0, "first answer does not wait");
	check(pacing.Take(5), "first answer");
	check(!pacing.Take(5), "one answer for one question");

	// Many questions within the second: one answer, when it is over.
	int sent = 0;
	int64_t last = 5;
	for (int64_t now = 1000; now <= 3000000; now += 1000) {
		if (now <= 2500000)
			pacing.Ask();
		if (pacing.Take(now)) {
			check(now - last >= MdnsPacing::kInterval, "a second between");
			last = now;
			sent++;
		}
	}
	check(sent == 2, "one answer a second");
	check(pacing.IsAsked(), "the last question is not lost");
	check(pacing.WaitTime(3000000, 1000) > 0, "it waits for its turn");
	check(pacing.Take(last + MdnsPacing::kInterval), "and is answered");

	pacing.Ask();
	pacing.Forget();
	check(!pacing.Take(100000000), "forgotten when not to be found");

	if (sFailures == 0)
		printf("mdns rules: all ok\n");
	return sFailures == 0 ? 0 : 1;
}
