/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

// On a disk that ignores case, <string.h> finds this file.
#include_next <string.h>

#include <string>

#include <OS.h>


class BString {
public:
	BString() {}
	BString(const char* string) : fString(string) {}

	const char* String() const { return fString.c_str(); }
	operator const char*() const { return String(); }
	bool operator==(const char* other) const { return fString == other; }
	bool operator<(const BString& other) const
		{ return fString < other.fString; }

	BString& operator<<(const char* string)
		{ fString += string; return *this; }
	BString& operator<<(char character)
		{ fString += character; return *this; }

private:
	std::string fString;
};
