/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DOCUMENT_TIME_H
#define DOCUMENT_TIME_H


// The time of a change or a comment as DOCX and ODT write it, an ISO 8601
// date in UTC: "2026-12-04T10:20:00Z". The Jamfile of a reader puts
// headers/compatibility/bsd on the include path for timegm().

#include <stdio.h>
#include <string.h>
#include <time.h>


//! "2026-12-04T10:20:00Z" (or only "2026-12-04") as seconds since 1970;
//! 0 when it is not a date.
inline time_t
document_parse_time(const char* text)
{
	if (text == NULL)
		return 0;
	struct tm parts;
	memset(&parts, 0, sizeof(parts));
	if (sscanf(text, "%d-%d-%dT%d:%d:%d", &parts.tm_year, &parts.tm_mon,
			&parts.tm_mday, &parts.tm_hour, &parts.tm_min, &parts.tm_sec) < 3)
		return 0;
	parts.tm_year -= 1900;
	parts.tm_mon -= 1;
	return timegm(&parts);
}


#endif	// DOCUMENT_TIME_H
