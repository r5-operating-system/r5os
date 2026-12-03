/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ZIP_READ_H
#define ZIP_READ_H


// One check before a zip entry is unpacked, for every reader of a package
// (ODT, DOCX). The uncompressed size is the one the archive records.

#include <document/DocumentLimits.h>

#include "miniz.h"


struct ZipBudget {
	mutable uint64	used;

	ZipBudget()
		:
		used(0)
	{
	}

	bool Allow(uint64 uncompressed, bool image) const
	{
		using namespace BDocumentKit;
		uint64 cap = image ? kMaxZipImageBytes : kMaxZipPartBytes;
		if (uncompressed > cap)
			return false;
		if (used > kMaxZipTotalBytes
			|| uncompressed > kMaxZipTotalBytes - used)
			return false;
		used += uncompressed;
		return true;
	}
};


inline void*
zip_extract(mz_zip_archive* zip, const char* name, const ZipBudget* budget,
	bool image, size_t* size)
{
	if (size != NULL)
		*size = 0;
	if (zip == NULL || name == NULL || name[0] == '\0')
		return NULL;
	int index = mz_zip_reader_locate_file(zip, name, NULL, 0);
	if (index < 0)
		return NULL;
	mz_zip_archive_file_stat stat;
	if (!mz_zip_reader_file_stat(zip, index, &stat))
		return NULL;
	if (budget != NULL && !budget->Allow(stat.m_uncomp_size, image))
		return NULL;
	size_t length = 0;
	void* data = mz_zip_reader_extract_to_heap(zip, index, &length, 0);
	if (size != NULL)
		*size = length;
	return data;
}


#endif	// ZIP_READ_H
