/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// Host test for StoredUIDs.h: which messages the IMAP add-on has stored.
// Only those can go to the Trash on the server when their file is gone.
#include <stdio.h>
#include <stdlib.h>

#include <set>

#include <StoredUIDs.h>


static int sFailures = 0;
static int sCases = 0;


static void
check(bool passed, const char* name)
{
	sCases++;
	if (!passed) {
		printf("FAIL %s\n", name);
		sFailures++;
	}
}


static bool
is_refused(const char* text)
{
	StoredUIDs uids;
	uids.Add(3);
	return !uids.SetTo(text, 7) && uids.IsEmpty();
}


int
main()
{
	{
		// 1200 messages, the connection is lost after the newest 100.
		StoredUIDs uids;
		for (uint32 uid = 701; uid <= 800; uid++)
			uids.Add(uid);
		check(!uids.Contains(700) && uids.Contains(701) && uids.Contains(800)
			&& !uids.Contains(801) && !uids.Contains(1), "broken off");
		check(uids.ToString(7) == "7 (701:800)", "one range");
	}
	{
		StoredUIDs uids;
		check(uids.ToString(7) == "7 ()", "empty text");
		check(uids.SetTo("7 ()", 7) && uids.IsEmpty(), "empty text read");
		check(!uids.Add(0) && uids.IsEmpty(), "0 is no UID");
		check(uids.Add(5) && !uids.Add(5), "twice");
		uids.Add(3);
		check(uids.ToString(7) == "7 (3,5)" && !uids.Contains(4), "gap");
		uids.Add(4);
		check(uids.ToString(7) == "7 (3:5)", "gap closed");
		uids.Add(UINT32_MAX);
		uids.Add(UINT32_MAX - 1);
		uids.Add(1);
		uids.Add(2);
		check(uids.ToString(7) == "7 (1:5,4294967294:4294967295)", "ends");
		check(uids.Contains(UINT32_MAX) && uids.Contains(1), "ends contained");
		StoredUIDs other;
		check(other.SetTo(uids.ToString(7), 7)
			&& other.ToString(7) == uids.ToString(7), "read back");
	}
	{
		StoredUIDs uids;
		uids.SetTo("7 (1:5,9)", 7);
		check(uids.Remove(3) && uids.ToString(7) == "7 (1:2,4:5,9)",
			"removed from the middle");
		check(uids.Remove(1) && uids.Remove(5) && uids.Remove(9)
			&& uids.ToString(7) == "7 (2,4)", "removed at the ends");
		check(!uids.Remove(3) && !uids.Remove(0) && !uids.Remove(9),
			"nothing to remove");
		check(uids.Remove(2) && uids.Remove(4) && uids.IsEmpty(),
			"all removed");
		uids.Add(UINT32_MAX);
		check(uids.Remove(UINT32_MAX) && uids.IsEmpty(), "last UID removed");
	}
	check(is_refused("8 (1:5)"), "other UIDVALIDITY");
	check(is_refused(""), "no text");
	check(is_refused("7"), "only the validity");
	check(is_refused("7 (1:5"), "cut off");
	check(is_refused("7 (1:5,"), "cut off after a comma");
	check(is_refused("7 (1:5,7:"), "cut off in a range");
	check(is_refused("7 (1:5) "), "text after the end");
	check(is_refused("7 (5:1)"), "range backwards");
	check(is_refused("7 (1:5,3)"), "out of order");
	check(is_refused("7 (0:5)"), "UID 0");
	check(is_refused("7 (1:4294967296)"), "too large");
	check(is_refused("7 (a)"), "not a number");

	// Against a plain set, in random order.
	srand(1);
	StoredUIDs uids;
	std::set<uint32> expected;
	bool same = true;
	for (int i = 0; i < 2000; i++) {
		uint32 uid = 1 + rand() % 1500;
		if (rand() % 3 == 0)
			same &= uids.Remove(uid) == (expected.erase(uid) > 0);
		else
			same &= uids.Add(uid) == expected.insert(uid).second;
	}
	StoredUIDs copy;
	same &= copy.SetTo(uids.ToString(1), 1);
	for (uint32 uid = 0; uid <= 1501; uid++)
		same &= copy.Contains(uid) == (expected.count(uid) > 0);
	check(same, "random order");

	if (sFailures > 0)
		return 1;
	printf("ok IMAP stored UIDs %d cases\n", sCases);
	return 0;
}
