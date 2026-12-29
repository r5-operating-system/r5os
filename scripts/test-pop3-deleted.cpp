/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// Host test for DeletedMessages.h: which messages the POP3 add-on deletes on
// the server, which is for good (#5878). The numbered cases are those of the
// issue.
#include <stdio.h>
#include <stdlib.h>

#include <DeletedMessages.h>


typedef std::vector<std::string> UIDList;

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


static LocalMessages
local(const UIDStrings& kept, const UIDStrings& trashed, bool complete = true)
{
	LocalMessages messages;
	messages.kept = kept;
	messages.trashed = trashed;
	messages.complete = complete;
	return messages;
}


int
main()
{
	const UIDList stored = {"a", "b"};
	UIDStrings seen;

	check(find_deleted_messages(stored, local({"a", "b"}, {}), seen).empty()
		&& seen.empty(), "a message that is there stays");
	check(find_deleted_messages(stored, local({"b"}, {}), seen).empty()
		&& seen.empty(),
		"1: a file that is nowhere may have been moved: it stays");
	check(find_deleted_messages(stored, local({"b"}, {"a"}), seen).empty()
		&& seen == UIDStrings({"a"}),
		"in the Trash it stays on the server, as before");
	check(find_deleted_messages(stored, local({"b"}, {}, false), seen).empty()
		&& seen == UIDStrings({"a"}),
		"with a disk or file that cannot be read nothing is deleted");
	check(find_deleted_messages(stored, local({"b"}, {}), seen)
			== UIDList({"a"}),
		"gone from the Trash it is deleted");
	check(find_deleted_messages(stored, local({"b"}, {}), seen)
			== UIDList({"a"}),
		"and again when the server did not do it");
	check(find_deleted_messages({"b"}, local({"b"}, {}), seen).empty()
		&& seen.empty(), "and it is forgotten when the server did");

	seen = UIDStrings({"a"});
	check(find_deleted_messages(stored, local({"a", "b"}, {}), seen).empty()
		&& seen.empty(), "4: restored from the Trash it stays");
	check(find_deleted_messages(stored, local({"b"}, {}), seen).empty(),
		"4: and a move after that does not delete it");

	seen.clear();
	check(find_deleted_messages(stored, local({"a", "b"}, {"a"}), seen).empty()
		&& seen.empty(), "a copy in the Trash is not the message");

	if (sFailures > 0) {
		printf("%d of %d checks failed\n", sFailures, sCases);
		return EXIT_FAILURE;
	}
	printf("all %d checks passed\n", sCases);
	return EXIT_SUCCESS;
}
