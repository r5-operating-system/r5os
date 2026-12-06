/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include "SupportDefs.h"
#include <string>
#include <vector>
#include <utility>
class BMessage {
public:
	uint32 what;
	std::vector<std::pair<std::string, std::string> > strings;
	std::vector<std::pair<std::string, int32> > ints;
	BMessage(uint32 w = 0) : what(w) {}
	status_t AddString(const char* n, const char* v) { strings.push_back({n, v}); return B_OK; }
	status_t AddInt32(const char* n, int32 v) { ints.push_back({n, v}); return B_OK; }
};
extern std::vector<BMessage> gSent;
class BMessenger {
public:
	status_t SendMessage(BMessage* m) const { gSent.push_back(*m); return B_OK; }
};
