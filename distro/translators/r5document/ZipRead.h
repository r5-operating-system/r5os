/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ZIP_READ_H
#define ZIP_READ_H


// One check before a zip entry is unpacked, for every reader of a package
// (ODT, DOCX). The uncompressed size is the one the archive records.

#include <document/DocumentLimits.h>

#include <string>
#include <strings.h>

#include "miniz.h"


class ZipBudget {
public:
	ZipBudget()
		:
		fUsed(0),
		fSkippedImage(false),
		fSkippedPart(false),
		fMainTaken(false)
	{
	}

	// The package's main part (content.xml, the officeDocument target),
	// named by the reader: it may be larger than the other parts and is
	// not counted in the total the first time it is unpacked.
	void SetMainPart(const char* name)
	{
		fMainPart = name != NULL ? name : "";
		fMainTaken = false;
	}

	bool SkippedImage() const { return fSkippedImage; }
	bool SkippedPart() const { return fSkippedPart; }

	// Every unpacking counts, also of a part unpacked before: the
	// document keeps a copy each time.
	bool Allow(uint64 uncompressed, bool image, const char* name) const
	{
		using namespace BDocumentKit;
		bool main = !image && !fMainTaken && name != NULL
			&& !fMainPart.empty()
			&& strcasecmp(name, fMainPart.c_str()) == 0;
		uint64 cap = image ? kMaxZipImageBytes
			: (main ? kMaxZipMainBytes : kMaxZipPartBytes);
		bool over = uncompressed > cap;
		if (!over && !main && (fUsed > kMaxZipTotalBytes
				|| uncompressed > kMaxZipTotalBytes - fUsed))
			over = true;
		if (over) {
			if (image)
				fSkippedImage = true;
			else if (!main)
				fSkippedPart = true;
			return false;
		}
		if (main)
			fMainTaken = true;
		else
			fUsed += uncompressed;
		return true;
	}

private:
	mutable uint64		fUsed;
	mutable bool		fSkippedImage;
	mutable bool		fSkippedPart;
	std::string			fMainPart;
	mutable bool		fMainTaken;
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
