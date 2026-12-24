// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The host's locale.h, with the category numbers of Haiku's.
#include_next <locale.h>
#ifndef LC_LAST
#	undef LC_ALL
#	undef LC_COLLATE
#	undef LC_CTYPE
#	undef LC_MONETARY
#	undef LC_NUMERIC
#	undef LC_TIME
#	undef LC_MESSAGES
#	undef LC_ALL_MASK
#	define LC_ALL		0
#	define LC_COLLATE	1
#	define LC_CTYPE		2
#	define LC_MONETARY	3
#	define LC_NUMERIC	4
#	define LC_TIME		5
#	define LC_MESSAGES	6
#	define LC_LAST		LC_MESSAGES
#	define LC_ALL_MASK	0x3f
extern "C" {
char* setlocale(int category, const char* locale);
locale_t newlocale(int mask, const char* locale, locale_t base);
locale_t duplocale(locale_t locale);
void freelocale(locale_t locale);
locale_t uselocale(locale_t locale);
const char* getlocalename_l(int category, locale_t locale);
double strtod_l(const char* string, char** end, locale_t locale);
}
#endif
