/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-log.cpp: only what Log.cpp uses. */
#pragma once

#include <map>
#include <string>

#include <OS.h>
#include <String.h>


class BMessage {
public:
	status_t AddString(const char* name, const BString& value)
	{
		strings[name] = value.String();
		return B_OK;
	}
	status_t AddInt32(const char* name, int32 value)
	{
		numbers[name] = value;
		return B_OK;
	}
	status_t AddBool(const char* name, bool value)
	{
		numbers[name] = value;
		return B_OK;
	}

	std::map<std::string, std::string> strings;
	std::map<std::string, int32> numbers;
};
