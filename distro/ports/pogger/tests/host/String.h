/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * As much of BString as HtmlToText.cpp uses, for the build computer.
 */
// On a disk that sees no capitals, <string.h> finds this file too.
#include_next <string.h>

#ifndef POGGER_HOST_STRING_H
#define POGGER_HOST_STRING_H


#include <stdint.h>
#include <strings.h>

#include <string>


typedef int32_t int32;
typedef uint8_t uint8;


class BString {
public:
	BString() {}
	BString(const char* text) : fText(text) {}
	BString(const char* text, int32 length) : fText(text, length) {}

	const char* String() const { return fText.c_str(); }
	int32 Length() const { return (int32)fText.size(); }
	bool IsEmpty() const { return fText.empty(); }
	char ByteAt(int32 index) const
	{
		return index >= 0 && index < Length() ? fText[index] : '\0';
	}

	char* LockBuffer(int32 length)
	{
		fText.resize(length + 1);
		return &fText[0];
	}

	void UnlockBuffer(int32 length) { fText.resize(length); }

	BString& Trim()
	{
		const char* const kSpace = " \t\r\n\f\v";
		fText.erase(0, fText.find_first_not_of(kSpace));
		fText.erase(fText.find_last_not_of(kSpace) + 1);
		return *this;
	}

	int32 IFindFirst(const char* text) const
	{
		const char* const found = strcasestr(fText.c_str(), text);
		return found != NULL ? (int32)(found - fText.c_str()) : -1;
	}

	BString& Remove(int32 from, int32 length)
	{
		fText.erase(from, length);
		return *this;
	}

	BString& ReplaceAll(const char* text, const char* with)
	{
		size_t at = 0;
		while ((at = fText.find(text, at)) != std::string::npos) {
			fText.replace(at, strlen(text), with);
			at += strlen(with);
		}
		return *this;
	}

	BString& operator<<(char byte)
	{
		fText += byte;
		return *this;
	}

private:
	std::string fText;
};


#endif	// POGGER_HOST_STRING_H
