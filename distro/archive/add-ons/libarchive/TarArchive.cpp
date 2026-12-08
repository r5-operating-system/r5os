/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tar add-on of the Archive Kit (R5Archive.h, #4973): tar, tar.gz,
 * tar.bz2, tar.xz and tar.zst, read and written with libarchive
 * (BSD-2-Clause). Each is a format of its own, so the Archives page in
 * Settings has a row for each and a program names the one it writes.
 * A .gz, .bz2, .xz or .zst without a tar inside is not an archive here.
 */


#include "LibArchiveAddOn.h"

#include <new>
#include <stdio.h>

#include <archive.h>


using namespace BArchiveKit;


static int
enable_reading(struct archive* archive)
{
	int results[] = {
		archive_read_support_format_tar(archive),
		archive_read_support_filter_gzip(archive),
		archive_read_support_filter_bzip2(archive),
		archive_read_support_filter_xz(archive),
		archive_read_support_filter_zstd(archive)
	};
	int worst = ARCHIVE_OK;
	for (size_t i = 0; i < sizeof(results) / sizeof(results[0]); i++) {
		if (results[i] < worst)
			worst = results[i];
	}
	return worst;
}


// pax restricted: plain ustar, with a pax header only for what ustar
// cannot hold (long or UTF-8 names, large files).
static int
set_up_tar(struct archive* archive, int32 level, bool solid)
{
	(void)level;
	(void)solid;
	return archive_write_set_format_pax_restricted(archive);
}


static int
set_up_compressed(struct archive* archive, int filterResult,
	const char* filter, int32 level)
{
	int result = archive_write_set_format_pax_restricted(archive);
	if (result < ARCHIVE_WARN)
		return result;
	if (filterResult < ARCHIVE_WARN)
		return filterResult;
	char value[16];
	snprintf(value, sizeof(value), "%" B_PRId32, level);
	return archive_write_set_filter_option(archive, filter,
		"compression-level", value);
}


static int
set_up_gzip(struct archive* archive, int32 level, bool solid)
{
	(void)solid;
	return set_up_compressed(archive, archive_write_add_filter_gzip(archive),
		"gzip", libarchive_level(level, 1, 6, 9));
}


static int
set_up_bzip2(struct archive* archive, int32 level, bool solid)
{
	(void)solid;
	// bzip2's own default is its largest block, 9.
	return set_up_compressed(archive, archive_write_add_filter_bzip2(archive),
		"bzip2", libarchive_level(level, 1, 9, 9));
}


static int
set_up_xz(struct archive* archive, int32 level, bool solid)
{
	(void)solid;
	return set_up_compressed(archive, archive_write_add_filter_xz(archive),
		"xz", libarchive_level(level, 1, 6, 9));
}


static int
set_up_zstd(struct archive* archive, int32 level, bool solid)
{
	(void)solid;
	// 19 is zstd's highest level that needs no "ultra" window.
	return set_up_compressed(archive, archive_write_add_filter_zstd(archive),
		"zstd", libarchive_level(level, 1, 3, 19));
}


static const uint32 kReadWrite = B_ARCHIVE_CAN_READ | B_ARCHIVE_CAN_WRITE;


static const libarchive_format kFormats[] = {
	{ "tar", "Tar", "application/x-tar", "tar", kReadWrite, 0,
		{ ARCHIVE_FORMAT_TAR, 0 }, ARCHIVE_FILTER_NONE, 0.7f, &set_up_tar },
	{ "tar.gz", "Tar.gz", "application/x-gzip", "tar.gz tgz", kReadWrite,
		B_ARCHIVE_OPTION_LEVEL, { ARCHIVE_FORMAT_TAR, 0 }, ARCHIVE_FILTER_GZIP,
		0.8f, &set_up_gzip },
	{ "tar.bz2", "Tar.bz2", "application/x-bzip2", "tar.bz2 tbz2 tbz",
		kReadWrite, B_ARCHIVE_OPTION_LEVEL, { ARCHIVE_FORMAT_TAR, 0 },
		ARCHIVE_FILTER_BZIP2, 0.8f, &set_up_bzip2 },
	{ "tar.xz", "Tar.xz", "application/x-xz", "tar.xz txz", kReadWrite,
		B_ARCHIVE_OPTION_LEVEL, { ARCHIVE_FORMAT_TAR, 0 }, ARCHIVE_FILTER_XZ,
		0.8f, &set_up_xz },
	{ "tar.zst", "Tar.zst", "application/zstd", "tar.zst tzst", kReadWrite,
		B_ARCHIVE_OPTION_LEVEL, { ARCHIVE_FORMAT_TAR, 0 }, ARCHIVE_FILTER_ZSTD,
		0.8f, &set_up_zstd }
};


extern "C" _EXPORT BArchiveAddOn*
instantiate_archive_add_on()
{
	return new(std::nothrow) LibArchiveAddOn(kFormats,
		sizeof(kFormats) / sizeof(kFormats[0]), &enable_reading);
}
