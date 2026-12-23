/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// The header of a message file. Checked on the host by
// scripts/test-imap-copyuid.cpp.
#ifndef IMAP_MESSAGE_HEADER_H
#define IMAP_MESSAGE_HEADER_H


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


}	// namespace IMAP


#endif	// IMAP_MESSAGE_HEADER_H
