/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rar add-on of the Archive Kit (R5Archive.h, #4975): reads RAR 4 and
 * RAR 5 archives with libarchive's own readers (BSD-2-Clause). It never
 * uses unRAR, whose license does not fit R5, and there is no rar writer.
 * An encrypted rar is shown but its files are not opened: no crypto
 * library is linked.
 */


#include "LibArchiveAddOn.h"

#include <new>

#include <archive.h>


using namespace BArchiveKit;


static int
enable_reading(struct archive* archive)
{
	int result = archive_read_support_format_rar(archive);
	int result5 = archive_read_support_format_rar5(archive);
	return result < result5 ? result : result5;
}


static const libarchive_format kFormats[] = {
	{ "rar", "RAR", "application/x-rar", "rar", B_ARCHIVE_CAN_READ, 0,
		{ ARCHIVE_FORMAT_RAR, ARCHIVE_FORMAT_RAR_V5 }, ARCHIVE_FILTER_NONE,
		0.8f, NULL }
};


extern "C" _EXPORT BArchiveAddOn*
instantiate_archive_add_on()
{
	return new(std::nothrow) LibArchiveAddOn(kFormats,
		sizeof(kFormats) / sizeof(kFormats[0]), &enable_reading);
}
