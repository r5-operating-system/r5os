/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EMBEDDED_PICTURE_H
#define EMBEDDED_PICTURE_H


// The small picture of the first page that an office program keeps inside
// a document package, as a B_TRANSLATOR_BITMAP: Thumbnails/thumbnail.png in
// ODT (always written by LibreOffice), docProps/thumbnail.jpeg in DOCX
// (sometimes written by Word). Tracker's thumbnails and ShowImage use it
// (docs/design/TRACKER-2027.md, section 4).

#include <Bitmap.h>
#include <BitmapStream.h>
#include <DataIO.h>
#include <TranslationUtils.h>

#include <stdlib.h>
#include <string.h>

#include "ZipRead.h"


// No package larger than this is read for its picture.
static const off_t kMaxPictureSourceSize = 256 * 1024 * 1024;


inline status_t
embedded_picture_to_bitmap(BPositionIO* source, const char* const* names,
	BPositionIO* target)
{
	if (source == NULL || names == NULL || target == NULL)
		return B_BAD_VALUE;
	// Review 2.1: a picture that is itself a package would come back here
	// through the translators, level after level.
	static thread_local bool sReading = false;
	if (sReading)
		return B_NO_TRANSLATOR;
	struct Guard {
		Guard() { sReading = true; }
		~Guard() { sReading = false; }
	} guard;

	off_t size = source->Seek(0, SEEK_END);
	source->Seek(0, SEEK_SET);
	if (size <= 0 || size > kMaxPictureSourceSize)
		return B_NO_TRANSLATOR;
	void* data = malloc(size);
	if (data == NULL)
		return B_NO_MEMORY;
	if (source->Read(data, size) != size) {
		free(data);
		return B_IO_ERROR;
	}

	mz_zip_archive zip;
	memset(&zip, 0, sizeof(zip));
	if (!mz_zip_reader_init_mem(&zip, data, size, 0)) {
		free(data);
		return B_NO_TRANSLATOR;
	}

	ZipBudget budget;
	BBitmap* bitmap = NULL;
	for (int32 i = 0; names[i] != NULL && bitmap == NULL; i++) {
		size_t length = 0;
		void* picture = zip_extract(&zip, names[i], &budget, true, &length);
		if (picture == NULL)
			continue;
		// PNG and JPEG come from the image translators; anything else is
		// not the picture.
		const uint8* bytes = (const uint8*)picture;
		bool png = length >= 8 && memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) == 0;
		bool jpeg = length >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8
			&& bytes[2] == 0xff;
		if (png || jpeg) {
			BMemoryIO input(picture, length);
			bitmap = BTranslationUtils::GetBitmap(&input);
		}
		mz_free(picture);
	}
	mz_zip_reader_end(&zip);
	free(data);
	if (bitmap == NULL)
		return B_NO_TRANSLATOR;

	BBitmapStream stream(bitmap);
	off_t streamSize = stream.Size();
	stream.Seek(0, SEEK_SET);
	status_t status = B_OK;
	char buffer[16384];
	for (off_t done = 0; done < streamSize && status == B_OK;) {
		ssize_t bytes = stream.Read(buffer, sizeof(buffer));
		if (bytes <= 0) {
			status = bytes < 0 ? (status_t)bytes : B_IO_ERROR;
			break;
		}
		if (target->Write(buffer, bytes) != bytes)
			status = B_IO_ERROR;
		done += bytes;
	}
	BBitmap* detached = NULL;
	stream.DetachBitmap(&detached);
	delete detached;
	return status;
}


#endif	// EMBEDDED_PICTURE_H
