/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// Which messages of a POP3 account the person deleted. Checked on the host by
// scripts/test-pop3-deleted.cpp.
#ifndef DELETED_MESSAGES_H
#define DELETED_MESSAGES_H


#include <set>
#include <string>
#include <vector>


typedef std::set<std::string> UIDStrings;


//!	Where the files of an account's messages are, as one look found them.
struct LocalMessages {
	LocalMessages()
		:
		complete(true)
	{
	}

	// Every disk and every file could be read.
	bool		complete;
	UIDStrings	trashed;
	// Anywhere but in the Trash.
	UIDStrings	kept;
};


/*!	A message without a file may have been moved: to a disk that is not there
	now, or to one that keeps no attributes. The server removes it for good, so
	only one that was seen in the Trash counts as deleted, once it is gone from
	there too.

	\a stored are the messages that were fetched and that the server still has.
	\a seen are those that were in the Trash at an earlier look; it is brought
	up to date, and kept for the next one. A message that is deleted stays in
	it until the server no longer lists it.
*/
static inline std::vector<std::string>
find_deleted_messages(const std::vector<std::string>& stored,
	const LocalMessages& local, UIDStrings& seen)
{
	std::vector<std::string> deleted;
	UIDStrings nowSeen;
	for (size_t i = 0; i < stored.size(); i++) {
		const std::string& uid = stored[i];
		if (local.kept.count(uid) > 0)
			continue;
		if (local.trashed.count(uid) == 0) {
			if (seen.count(uid) == 0)
				continue;
			if (local.complete)
				deleted.push_back(uid);
		}
		nowSeen.insert(uid);
	}
	seen.swap(nowSeen);
	return deleted;
}


#endif	// DELETED_MESSAGES_H
