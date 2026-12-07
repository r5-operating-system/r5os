/*
 * Copyright 2012-2024, Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

#include "StringForRate.h"

#include <stdio.h>

#include <Catalog.h>
#include <NumberFormat.h>
#include <StringFormat.h>
#include <SystemCatalog.h>


using BPrivate::gSystemCatalog;


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StringForRate"


namespace BPrivate {


const char*
string_for_rate(double rate, char* string, size_t stringSize)
{
	const char* kFormats[] = {
		B_TRANSLATE_MARK_COMMENT("{0, plural, one{%s byte/s} other{%s bytes/s}}",
			"units per second"),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// R5 shows KB, MB, GB and TB, as Windows does. The base stays 1024;
		// only the labels changed from KiB/s, MiB/s, GiB/s and TiB/s.
		B_TRANSLATE_MARK_COMMENT("%s KB/s", "units per second"),
		B_TRANSLATE_MARK_COMMENT("%s MB/s", "units per second"),
		B_TRANSLATE_MARK_COMMENT("%s GB/s", "units per second"),
		B_TRANSLATE_MARK_COMMENT("%s TB/s", "units per second")
// SPDX-SnippetEnd
	};

	size_t index = 0;
	while (index < B_COUNT_OF(kFormats) - 1 && rate >= 1024.0) {
		rate /= 1024.0;
		index++;
	}

	BString format;
	BStringFormat formatter(
		gSystemCatalog.GetString(kFormats[index], B_TRANSLATION_CONTEXT, "units per second"));
	formatter.Format(format, rate);

	BString printedRate;
	BNumberFormat numberFormat;
	numberFormat.SetPrecision(index == 0 ? 0 : 2);
	numberFormat.Format(printedRate, rate);

	snprintf(string, stringSize, format.String(), printedRate.String());

	return string;
}


}	// namespace BPrivate

