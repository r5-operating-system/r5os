/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The 7z add-on of the Archive Kit (R5Archive.h, #4974): reads and writes
 * 7z archives with libarchive (BSD-2-Clause), LZMA2. libarchive's 7z writer
 * puts every file in one solid block when it compresses, and has no way to
 * do otherwise, so the format says B_ARCHIVE_OPTION_ALWAYS_SOLID and the
 * Archives page shows "Solid" on and gray (owner, 7 Dec 2026). An encrypted
 * 7z is refused: no crypto library is linked.
 */


#include "LibArchiveAddOn.h"

#include <new>
#include <stdio.h>

#include <archive.h>


using namespace BArchiveKit;


static int
enable_reading(struct archive* archive)
{
	return archive_read_support_format_7zip(archive);
}


static int
set_up_7z(struct archive* archive, int32 level, bool solid)
{
	(void)solid;
	int result = archive_write_set_format_7zip(archive);
	if (result < ARCHIVE_WARN)
		return result;
	result = archive_write_set_format_option(archive, "7zip", "compression",
		"lzma2");
	if (result < ARCHIVE_WARN)
		return result;
	char value[16];
	snprintf(value, sizeof(value), "%" B_PRId32,
		libarchive_level(level, 1, 6, 9));
	return archive_write_set_format_option(archive, "7zip",
		"compression-level", value);
}


static const libarchive_format kFormats[] = {
	{ "7z", "7z", "application/x-7z-compressed", "7z",
		B_ARCHIVE_CAN_READ | B_ARCHIVE_CAN_WRITE,
		B_ARCHIVE_OPTION_LEVEL | B_ARCHIVE_OPTION_ALWAYS_SOLID,
		{ ARCHIVE_FORMAT_7ZIP, 0 }, ARCHIVE_FILTER_NONE, 0.8f, &set_up_7z }
};


extern "C" _EXPORT BArchiveAddOn*
instantiate_archive_add_on()
{
	return new(std::nothrow) LibArchiveAddOn(kFormats,
		sizeof(kFormats) / sizeof(kFormats[0]), &enable_reading);
}
