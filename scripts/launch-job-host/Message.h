/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <map>
#include <string>
#include <vector>

#include <String.h>


// Whoever sent a message sees its replies in "sReplies".
class BMessage {
public:
	BMessage(uint32 what = 0) : what(what) {}

	status_t AddInt32(const char* name, int32 value)
		{ fNumbers[name] = value; return B_OK; }
	status_t SetInt32(const char* name, int32 value)
		{ return AddInt32(name, value); }
	int32 GetInt32(const char* name, int32 fallback) const
	{
		std::map<std::string, int32>::const_iterator found
			= fNumbers.find(name);
		return found != fNumbers.end() ? found->second : fallback;
	}

	bool HasString(const char*) const { return false; }
	const char* GetString(const char*, const char* fallback = NULL) const
		{ return fallback; }
	status_t RemoveData(const char* name)
		{ fNumbers.erase(name); return B_OK; }

	status_t SendReply(BMessage* reply)
		{ sReplies.push_back(*reply); return B_OK; }

	uint32 what;
	static std::vector<BMessage> sReplies;

private:
	std::map<std::string, int32> fNumbers;
};
