/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ZIP_READ_H
#define ZIP_READ_H


// One check before a zip entry is unpacked, for every reader of a package
// (ODT, DOCX). The uncompressed size is the one the archive records.

#include <document/DocumentLimits.h>

#include <cstring>
#include <set>
#include <string>

#include "miniz.h"


struct ZipBudget {
	mutable uint64					used;
	mutable bool					skippedImage;
	mutable bool					skippedPart;
	mutable std::set<std::string>	seen;

	ZipBudget()
		:
		used(0),
		skippedImage(false),
		skippedPart(false)
	{
	}

	bool SkippedImage() const { return skippedImage; }
	bool SkippedPart() const { return skippedPart; }

	bool Allow(uint64 uncompressed, bool image, const char* name) const
	{
		using namespace BDocumentKit;
		bool main = false;
		if (name != NULL && name[0] != '\0') {
			const char* base = name;
			for (const char* p = name; *p != '\0'; p++) {
				if (*p == '/' || *p == '\\')
					base = p + 1;
			}
			main = strcmp(base, "document.xml") == 0
				|| strcmp(base, "content.xml") == 0;
			if (!seen.insert(std::string(name)).second)
				return true;
		}
		uint64 cap = image ? kMaxZipImageBytes
			: (main ? kMaxZipMainBytes : kMaxZipPartBytes);
		bool over = uncompressed > cap;
		if (!over && !main && (used > kMaxZipTotalBytes
				|| uncompressed > kMaxZipTotalBytes - used))
			over = true;
		if (over) {
			if (name != NULL)
				seen.erase(std::string(name));
			if (image)
				skippedImage = true;
			else if (!main)
				skippedPart = true;
			return false;
		}
		if (!main)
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
	if (budget != NULL && !budget->Allow(stat.m_uncomp_size, image, name))
		return NULL;
	size_t length = 0;
	void* data = mz_zip_reader_extract_to_heap(zip, index, &length, 0);
	if (size != NULL)
		*size = length;
	return data;
}


#endif	// ZIP_READ_H
