/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * As much of BStringList as HtmlToText.cpp uses, for the build computer.
 */
#ifndef POGGER_HOST_STRING_LIST_H
#define POGGER_HOST_STRING_LIST_H


#include <String.h>

#include <vector>


class BStringList {
public:
	bool Add(const BString& text)
	{
		fTexts.push_back(text);
		return true;
	}

	int32 CountStrings() const { return (int32)fTexts.size(); }

private:
	std::vector<BString> fTexts;
};


#endif	// POGGER_HOST_STRING_LIST_H
