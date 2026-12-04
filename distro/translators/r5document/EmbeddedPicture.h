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

#include "ZipRead.h"


// No package larger than this is read for its picture.
static const off_t kMaxPictureSourceSize = 256 * 1024 * 1024;


inline status_t
embedded_picture_to_bitmap(BPositionIO* source, const char* const* names,
	BPositionIO* target)
{
	if (source == NULL || names == NULL || target == NULL)
		return B_BAD_VALUE;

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
		BMemoryIO input(picture, length);
		// PNG and JPEG come from the image translators.
		bitmap = BTranslationUtils::GetBitmap(&input);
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
