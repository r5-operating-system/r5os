/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <vector>

#include <String.h>


class BStringList {
public:
	bool Add(const BString& string)
		{ fStrings.push_back(string); return true; }
	bool HasString(const char* string) const
	{
		for (size_t i = 0; i < fStrings.size(); i++) {
			if (fStrings[i] == string)
				return true;
		}
		return false;
	}
	int32 CountStrings() const { return fStrings.size(); }
	bool IsEmpty() const { return fStrings.empty(); }
	const BString& StringAt(int32 index) const { return fStrings[index]; }

private:
	std::vector<BString> fStrings;
};
