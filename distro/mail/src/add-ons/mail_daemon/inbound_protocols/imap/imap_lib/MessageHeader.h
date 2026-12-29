/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// The header of a message file. Checked on the host by
// scripts/test-imap-copyuid.cpp.
#ifndef IMAP_MESSAGE_HEADER_H
#define IMAP_MESSAGE_HEADER_H


#include <string.h>
#include <strings.h>

#include <SupportDefs.h>


namespace IMAP {


/*!	The size of the header in \a data with the empty line that ends it, or 0
	when that line is not there.
*/
static inline size_t
header_length(const char* data, size_t size)
{
	size_t line = 0;
	for (size_t i = 0; i < size; i++) {
		if (data[i] != '\n')
			continue;
		if (i == line || (i == line + 1 && data[line] == '\r'))
			return i + 1;
		line = i + 1;
	}
	return 0;
}


/*!	Copies \a data to \a to with a CR before every LF that has none, and
	returns the size. Only the size when \a to is NULL.
*/
static inline size_t
with_crlf(const char* data, size_t size, char* to)
{
	size_t length = 0;
	for (size_t i = 0; i < size; i++) {
		if (data[i] == '\n' && (i == 0 || data[i - 1] != '\r')) {
			if (to != NULL)
				to[length] = '\r';
			length++;
		}
		if (to != NULL)
			to[length] = data[i];
		length++;
	}
	return length;
}


/*!	Copies the Message-ID in \a header, with its angle brackets, to \a id.
	False when there is none, or when it cannot be searched for: it goes to
	the server in a quoted string, which is 7-bit without line breaks.
*/
static inline bool
find_message_id(const char* header, size_t size, char* id, size_t idSize)
{
	static const char kName[] = "Message-ID:";
	static const size_t kNameLength = sizeof(kName) - 1;

	const char* end = header + size;
	const char* line = header;
	while (line < end) {
		const char* next = (const char*)memchr(line, '\n', end - line);
		next = next != NULL ? next + 1 : end;
		if ((size_t)(next - line) < kNameLength
			|| strncasecmp(line, kName, kNameLength) != 0) {
			line = next;
			continue;
		}

		// The value may be on the lines after it that start with a space.
		while (next < end && (*next == ' ' || *next == '\t')) {
			next = (const char*)memchr(next, '\n', end - next);
			next = next != NULL ? next + 1 : end;
		}
		const char* start = (const char*)memchr(line, '<', next - line);
		if (start == NULL)
			return false;
		const char* stop = (const char*)memchr(start, '>', next - start);
		if (stop == NULL)
			return false;
		size_t length = stop + 1 - start;
		if (length < 3 || length >= idSize)
			return false;
		for (size_t i = 0; i < length; i++) {
			if (start[i] <= ' ' || start[i] >= 0x7f)
				return false;
		}
		memcpy(id, start, length);
		id[length] = '\0';
		return true;
	}
	return false;
}


}	// namespace IMAP


#endif	// IMAP_MESSAGE_HEADER_H
