/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ZIP_NAME_H
#define ZIP_NAME_H


// The name of a part a writer puts in a package (ODT, DOCX) as it was read:
// a relative path inside the package, never one that leaves it.

#include <string.h>


inline bool
is_safe_part_name(const char* name)
{
	if (name == NULL || name[0] == '\0' || name[0] == '/' || name[0] == '\\'
		|| strlen(name) > 1024)
		return false;
	const char* segment = name;
	for (const char* p = name; ; p++) {
		if (*p == '/' || *p == '\0') {
			size_t length = p - segment;
			// "..", "." and empty segments; "C:" as the first one.
			if ((length == 2 && segment[0] == '.' && segment[1] == '.')
				|| (length == 1 && segment[0] == '.')
				|| (length == 0 && *p == '/')
				|| (segment == name && length == 2 && segment[1] == ':'))
				return false;
			if (*p == '\0')
				return true;
			segment = p + 1;
		} else if (*p == '\\' || static_cast<unsigned char>(*p) < 0x20)
			return false;
	}
}


#endif	// ZIP_NAME_H
