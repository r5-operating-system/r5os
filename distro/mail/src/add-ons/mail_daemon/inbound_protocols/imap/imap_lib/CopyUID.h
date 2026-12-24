/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// The UIDs in a COPYUID answer (RFC 4315). Checked on the host by
// scripts/test-imap-copyuid.cpp.
#ifndef IMAP_COPY_UID_H
#define IMAP_COPY_UID_H


#include <map>
#include <utility>
#include <vector>

#include <SupportDefs.h>


namespace IMAP {


/*!	Where copied or moved messages are now: the UIDs of the source mailbox
	to those of the target, which are valid with \a uidValidity only.
*/
struct CopiedMessages {
	CopiedMessages()
		:
		uidValidity(0)
	{
	}

	uint32						uidValidity;
	std::map<uint32, uint32>	uids;
};


// A set with more UIDs is refused: a few bytes can name 4 billion.
static const size_t kMaxCopiedUIDs = 100000;


/*!	Reads one UID (RFC 3501, nz-number) at \a text and moves it behind.
	False when there is none, or when it does not fit in 32 bits.
*/
static inline bool
parse_uid(const char*& text, uint32& uid)
{
	uint64 number = 0;
	const char* start = text;
	for (; *text >= '0' && *text <= '9'; text++) {
		number = number * 10 + (*text - '0');
		if (number > UINT32_MAX)
			return false;
	}
	uid = (uint32)number;
	return text != start && number != 0;
}


/*!	Reads a UID set such as "4:7,9" in its order. "7:4" is the same as
	"4:7", and "*" is not allowed (RFC 4315, 4).
*/
static inline bool
parse_uid_set(const char* text, std::vector<uint32>& uids)
{
	uids.clear();
	while (true) {
		uint32 first;
		if (!parse_uid(text, first))
			return false;
		uint32 last = first;
		if (*text == ':') {
			text++;
			if (!parse_uid(text, last))
				return false;
		}
		if (last < first)
			std::swap(first, last);
		if ((uint64)last - first >= kMaxCopiedUIDs - uids.size())
			return false;
		for (uint64 uid = first; uid <= last; uid++)
			uids.push_back((uint32)uid);

		if (*text == '\0')
			return true;
		if (*text++ != ',')
			return false;
	}
}


/*!	Adds the answer "COPYUID uidValidity from to" to \a copied. False, and
	nothing added, when the two sets do not belong together: a wrong UID
	would tie a file to someone else's message.
*/
static inline bool
add_copied_messages(CopiedMessages& copied, uint32 uidValidity,
	const char* from, const char* to)
{
	std::vector<uint32> fromUIDs;
	std::vector<uint32> toUIDs;
	if (uidValidity == 0 || !parse_uid_set(from, fromUIDs)
		|| !parse_uid_set(to, toUIDs) || fromUIDs.size() != toUIDs.size())
		return false;
	// Two answers are of one mailbox, unless it was made again in between.
	if (!copied.uids.empty() && copied.uidValidity != uidValidity)
		return false;

	copied.uidValidity = uidValidity;
	for (size_t i = 0; i < fromUIDs.size(); i++)
		copied.uids[fromUIDs[i]] = toUIDs[i];
	return true;
}


//!	Adds \a from to \a copied, if there is one; as above.
static inline void
add_copied_messages(CopiedMessages* copied, const CopiedMessages& from)
{
	if (copied == NULL || from.uids.empty()
		|| (!copied->uids.empty() && copied->uidValidity != from.uidValidity))
		return;

	copied->uidValidity = from.uidValidity;
	copied->uids.insert(from.uids.begin(), from.uids.end());
}


}	// namespace IMAP


#endif	// IMAP_COPY_UID_H
