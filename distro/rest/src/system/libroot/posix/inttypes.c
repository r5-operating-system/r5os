/*
** Copyright 2004, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
** Distributed under the terms of the MIT License.
*/

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */


#include <inttypes.h>
#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <wchar.h>
// SPDX-SnippetEnd


intmax_t
imaxabs(intmax_t number)
{
	return number > 0 ? number : -number;
}


imaxdiv_t
imaxdiv(intmax_t numer, intmax_t denom)
{
	imaxdiv_t result;

	result.quot = numer / denom;
	result.rem = numer % denom;

	if (numer >= 0 && result.rem < 0) {
		result.quot++;
		result.rem -= denom;
	}

	return result;
}


intmax_t
strtoimax(const char *string, char **_end, int base)
{
	return (intmax_t)strtoll(string, _end, base);
}


uintmax_t
strtoumax(const char *string, char **_end, int base)
{
	return (intmax_t)strtoull(string, _end, base);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/* POSIX (#3025): intmax_t and uintmax_t are 64 bits, like long long, so
   the wide string conversions are those of wcstoll() and wcstoull(), with
   the same overflow handling (ERANGE). */
intmax_t
wcstoimax(const wchar_t *string, wchar_t **_end, int base)
{
	return (intmax_t)wcstoll(string, _end, base);
}


uintmax_t
wcstoumax(const wchar_t *string, wchar_t **_end, int base)
{
	return (uintmax_t)wcstoull(string, _end, base);
}
// SPDX-SnippetEnd

