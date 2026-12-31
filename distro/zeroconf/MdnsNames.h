/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What another computer on the network may put in a name or an address that
 * is made from its mDNS answer. Only the C library, so
 * scripts/test-mdns-rules.cpp tests it on any computer.
 */
#ifndef R5_MDNS_NAMES_H
#define R5_MDNS_NAMES_H


#include <string.h>


/*!	Whether \a host can stand in an address as it is: letters, digits, '-',
	'_', dots, and the bytes of UTF-8 (RFC 6762 section 16 allows those in a
	.local name). Anything else could end the host part and start another.
*/
static inline int
r5_mdns_host_ok(const char* host)
{
	const char* p;

	if (host == NULL || host[0] == '\0' || host[0] == '.' || host[0] == '-')
		return 0;
	for (p = host; *p != '\0'; p++) {
		unsigned char c = (unsigned char)*p;
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'
				|| c >= 0x80))
			return 0;
		if (c == '.' && p[1] == '.')
			return 0;
	}
	return 1;
}


/*!	Whether \a text has no control characters: one of those in a queue name
	or a path would start a new line in what is sent to the printer.
*/
static inline int
r5_mdns_text_ok(const char* text)
{
	const char* p;

	for (p = text; *p != '\0'; p++) {
		unsigned char c = (unsigned char)*p;
		if (c < 0x20 || c == 0x7f)
			return 0;
	}
	return 1;
}


static inline int
r5_mdns_hex(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}


/*!	Whether \a path can stand behind the host in an address: no control
	character, space, '\', '?', '#' or '@', no ".." as a step, and none of
	that written as "%xx" either.
*/
static inline int
r5_mdns_path_ok(const char* path)
{
	const char* p = path;
	int dots = 0;
	int others = 0;

	for (;;) {
		unsigned char c = (unsigned char)*p;
		int end = c == '\0';
		if (c == '%') {
			int high = r5_mdns_hex(p[1]);
			int low = high < 0 ? -1 : r5_mdns_hex(p[2]);
			if (low < 0)
				return 0;
			c = (unsigned char)(high * 16 + low);
			p += 2;
			// a space is what "%20" is for
			if (c < 0x20 || c == 0x7f || c == '\\')
				return 0;
		} else if (!end && (c <= 0x20 || c == 0x7f || strchr("\\?#@", c)
				!= NULL))
			return 0;

		if (end || c == '/') {
			if (dots == 2 && others == 0)
				return 0;
			dots = 0;
			others = 0;
			if (end)
				return 1;
		} else if (c == '.')
			dots++;
		else
			others++;
		p++;
	}
}


#endif	// R5_MDNS_NAMES_H
