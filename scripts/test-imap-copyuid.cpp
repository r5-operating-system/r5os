/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// Host test for imap_lib/CopyUID.h, the UIDs in a COPYUID answer, and
// imap_lib/MessageHeader.h.
#include <stdio.h>

#include <string.h>

#include <CopyUID.h>
#include <MessageHeader.h>

using namespace IMAP;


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
is_set(const char* text, std::vector<uint32> expected)
{
	std::vector<uint32> uids;
	return parse_uid_set(text, uids) && uids == expected;
}


static bool
is_refused(const char* text)
{
	std::vector<uint32> uids;
	return !parse_uid_set(text, uids);
}


static size_t
length(const char* text)
{
	return header_length(text, strlen(text));
}


static bool
is_id(const char* header, const char* expected)
{
	char id[32];
	bool found = find_message_id(header, strlen(header), id, sizeof(id));
	return expected == NULL ? !found : found && strcmp(id, expected) == 0;
}


int
main()
{
	check(is_set("7", {7}), "one");
	check(is_set("4:7,9", {4, 5, 6, 7, 9}), "range and one");
	check(is_set("9,4:5", {9, 4, 5}), "the order stays");
	check(is_set("7:4", {4, 5, 6, 7}), "range backwards");
	check(is_set("4294967294:4294967295", {4294967294u, 4294967295u}),
		"the highest UIDs");

	check(is_refused(""), "empty");
	check(is_refused("0"), "zero");
	check(is_refused("*"), "star");
	check(is_refused("1:*"), "range to star");
	check(is_refused("4294967296"), "too large");
	check(is_refused("99999999999999999999999"), "much too large");
	check(is_refused("1,"), "ends with a comma");
	check(is_refused(",1"), "starts with a comma");
	check(is_refused("1:"), "open range");
	check(is_refused("1 2"), "space");
	check(is_refused("-1"), "negative");
	check(is_refused("1:4294967295"), "4 billion UIDs");
	check(is_refused("1:60000,70001:130000"), "too many in two ranges");

	CopiedMessages copied;
	check(add_copied_messages(copied, 5, "304,319:320", "3956:3958")
			&& copied.uidValidity == 5 && copied.uids.size() == 3
			&& copied.uids[304] == 3956 && copied.uids[319] == 3957
			&& copied.uids[320] == 3958,
		"the example of RFC 4315");
	check(add_copied_messages(copied, 5, "1", "4000")
			&& copied.uids.size() == 4 && copied.uids[1] == 4000,
		"a second answer");
	check(!add_copied_messages(copied, 6, "2", "4001")
			&& copied.uidValidity == 5 && copied.uids.size() == 4,
		"a second answer of another mailbox");

	CopiedMessages none;
	check(!add_copied_messages(none, 5, "1:2", "7") && none.uids.empty(),
		"different counts");
	check(!add_copied_messages(none, 0, "1", "7") && none.uids.empty(),
		"no UIDVALIDITY");
	check(!add_copied_messages(none, 5, "x", "7") && none.uids.empty(),
		"not a set");

	CopiedMessages all;
	add_copied_messages(&all, none);
	check(all.uids.empty() && all.uidValidity == 0, "nothing to add");
	add_copied_messages(&all, copied);
	check(all.uids.size() == 4 && all.uidValidity == 5, "add all");
	add_copied_messages(NULL, copied);

	check(length("A: b\r\n\r\ntext") == 8, "header with CRLF");
	check(length("A: b\n\ntext") == 6, "header with LF");
	check(length("A: b\r\n c\r\n\r\n") == 12, "only a header");
	check(length("A: b\r\n") == 0, "header without an end");
	check(length("\r\ntext") == 2, "no fields");
	check(length("") == 0, "no data");

	char lines[16];
	check(with_crlf("\na\r\nb\n\nc", 8, NULL) == 11
			&& with_crlf("\na\r\nb\n\nc", 8, lines) == 11
			&& memcmp(lines, "\r\na\r\nb\r\n\r\nc", 11) == 0,
		"line ends");
	check(with_crlf("", 0, NULL) == 0, "line ends, nothing");

	check(is_id("A: b\r\nMessage-ID: <a@b>\r\nC: d\r\n", "<a@b>"), "id");
	check(is_id("message-id:<a@b>", "<a@b>"), "id, small letters, no end");
	check(is_id("Message-ID:\r\n\t<a@b>\r\nC: d\r\n", "<a@b>"), "id folded");
	check(is_id("Message-ID: <a@b> (comment)\n", "<a@b>"), "id, comment");
	check(is_id("Message-ID: <0123456789012345678901234567>\n", "<0123456789"
		"012345678901234567>"), "id that just fits");
	check(is_id("Message-ID: <01234567890123456789012345678901>\n", NULL),
		"id too long");
	check(is_id("X-Message-ID: <a@b>\r\n", NULL), "another field");
	check(is_id("Message-ID: a@b\r\nC: <c@d>\r\n", NULL), "id of the next");
	check(is_id("Message-ID: <a@b\r\nC: d>\r\n", NULL), "id not closed");
	check(is_id("Message-ID: <a\r\n @b>\r\n", NULL), "id broken by a line");
	check(is_id("Message-ID: <\xc3\xa9@b>\r\n", NULL), "id not 7-bit");
	check(is_id("Message-ID: <>\r\n", NULL), "id empty");
	check(is_id("Message-ID:", NULL), "id, nothing");
	check(is_id("", NULL), "id, no header");

	if (sFailures != 0)
		return 1;
	printf("ok IMAP COPYUID %d cases\n", sCases);
	return 0;
}
