/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-log.cpp: only what Log.cpp uses. */
#pragma once

// On a disk that ignores case, <string.h> finds this file.
#include_next <string.h>

#include <stdarg.h>
#include <stdio.h>

#include <string>


class BString {
public:
	BString() {}
	BString(const char* string) : fString(string) {}

	const char* String() const { return fString.c_str(); }
	operator const char*() const { return String(); }
	bool operator==(const char* other) const { return fString == other; }

	__attribute__((format(printf, 2, 3)))
	BString& SetToFormat(const char* format, ...)
	{
		char buffer[512];
		va_list args;
		va_start(args, format);
		vsnprintf(buffer, sizeof(buffer), format, args);
		va_end(args);
		fString = buffer;
		return *this;
	}

private:
	std::string fString;
};
