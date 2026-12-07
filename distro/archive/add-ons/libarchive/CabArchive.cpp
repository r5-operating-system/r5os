/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The cab add-on of the Archive Kit (R5Archive.h, #4976): reads Microsoft
 * cabinet files with libarchive (BSD-2-Clause). Read only.
 */


#include "LibArchiveAddOn.h"

#include <new>

#include <archive.h>


using namespace BArchiveKit;


static int
enable_reading(struct archive* archive)
{
	return archive_read_support_format_cab(archive);
}


static const libarchive_format kFormats[] = {
	{ "cab", "Cab", "application/vnd.ms-cab-compressed", "cab",
		B_ARCHIVE_CAN_READ, 0, { ARCHIVE_FORMAT_CAB, 0 }, ARCHIVE_FILTER_NONE,
		0.8f, NULL }
};


extern "C" _EXPORT BArchiveAddOn*
instantiate_archive_add_on()
{
	return new(std::nothrow) LibArchiveAddOn(kFormats,
		sizeof(kFormats) / sizeof(kFormats[0]), &enable_reading);
}
