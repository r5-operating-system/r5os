/*
 * Copyright 2024-2025, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "PackageScreenshotRepository.h"

#include <unistd.h>
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <stdio.h>

#include <OS.h>
#include <String.h>
// SPDX-SnippetEnd

#include <AutoDeleter.h>
#include <TranslationUtils.h>

#include "FileIO.h"
#include "Logger.h"
#include "Model.h"
#include "StorageUtils.h"


static const uint32 kMaxRetainedCachedScreenshots = 25;


PackageScreenshotRepository::PackageScreenshotRepository(
	PackageScreenshotRepositoryListenerRef listener, Model* model)
	:
	fListener(listener),
	fModel(model)
{
	_Init();
}


PackageScreenshotRepository::~PackageScreenshotRepository()
{
	fListener.Unset();
	_CleanCache();
}


/*!	This method will load the specified screenshot from remote, but will by-pass
	the cache. It will load the data into a file before loading it in order to
	avoid the data needing to be resident in memory twice; thus saving memory
	use.
*/

status_t
PackageScreenshotRepository::LoadScreenshot(const ScreenshotCoordinate& coord,
	BitmapHolderRef& bitmapHolderRef)
{
	if (!coord.IsValid())
		return B_BAD_VALUE;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// One name per thread and time: tmpnam(NULL) shares one static buffer
	// with the other downloads.
	BString temporaryName;
	temporaryName.SetToFormat("%s/appsolutely-screenshot-%" B_PRId32 "-%" B_PRId64, P_tmpdir,
		find_thread(NULL), system_time());
	BPath temporaryFilePath(temporaryName.String());
// SPDX-SnippetEnd
	status_t result = _DownloadToLocalFile(coord, temporaryFilePath);
	const char* temporaryFilePathStr = temporaryFilePath.Path();

	if (result == B_OK) {
		FILE* file = fopen(temporaryFilePathStr, "rb");

		if (file == NULL) {
			HDERROR("unable to open the screenshot file for read at [%s]", temporaryFilePathStr);
			result = B_IO_ERROR;
		}

		if (result == B_OK) {
			BFileIO fileIo(file, true); // takes ownership
			BBitmap* bitmap = BTranslationUtils::GetBitmap(&fileIo);

			if (bitmap == NULL)
				return B_IO_ERROR;

			bitmapHolderRef.SetTo(new(std::nothrow) BitmapHolder(bitmap), true);
		}
	}

	// even if the temporary file cannot be deleted, still return that it was OK.

	if (remove(temporaryFilePathStr) != 0)
		HDERROR("unable to delete the temporary file [%s]", temporaryFilePathStr);

	return result;
}


status_t
PackageScreenshotRepository::CacheAndLoadScreenshot(const ScreenshotCoordinate& coord,
	BitmapHolderRef& bitmapHolderRef)
{
	if (!coord.IsValid())
		return B_BAD_VALUE;

	CacheScreenshot(coord);

	BPositionIO* data = NULL;
	status_t result = _CreateCachedData(coord, &data);

	if (result == B_OK) {
		ObjectDeleter<BPositionIO> dataDeleter(data);
		BBitmap* bitmap = BTranslationUtils::GetBitmap(data);

		if (bitmap == NULL)
			return B_IO_ERROR;

		bitmapHolderRef.SetTo(new(std::nothrow) BitmapHolder(bitmap), true);
	}

	return result;
}


status_t
PackageScreenshotRepository::HasCachedScreenshot(const ScreenshotCoordinate& coord, bool* value)
{
	if (value == NULL)
		debugger("expected the value to be supplied");

	*value = false;

	if (!coord.IsValid())
		return B_BAD_VALUE;

	BPath path = _DeriveCachePath(coord);
	const char* pathStr = path.Path();
	BEntry entry(pathStr);

	struct stat s = {};
	status_t result = entry.GetStat(&s);

	switch (result) {
		case B_ENTRY_NOT_FOUND:
			*value = false;
			return B_OK;
		case B_OK:
			*value = (s.st_size > 0);
			return B_OK;
		default:
			return result;
	}
}


status_t
PackageScreenshotRepository::CacheScreenshot(const ScreenshotCoordinate& coord)
{
	if (!coord.IsValid())
		return B_BAD_VALUE;

	bool present = false;
	status_t result = HasCachedScreenshot(coord, &present);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A screenshot already on disk is reported as well, so a listener that
	// decodes pictures off its window thread gets it the same way.
	if (result == B_OK && present) {
		fListener->ScreenshotCached(coord);
		return result;
	}
// SPDX-SnippetEnd

	if (result == B_OK)
		result = _DownloadToLocalFile(coord, _DeriveCachePath(coord));

	return result;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Decodes the screenshot from the disk cache only; never downloads.
	B_ENTRY_NOT_FOUND (or another error) when it is not cached. LoadScreenshot()
	downloads again each time, and reports that download to the listener.
*/
status_t
PackageScreenshotRepository::LoadCachedScreenshot(const ScreenshotCoordinate& coord,
	BitmapHolderRef& bitmapHolderRef)
{
	if (!coord.IsValid())
		return B_BAD_VALUE;

	bool present = false;
	status_t result = HasCachedScreenshot(coord, &present);
	if (result != B_OK)
		return result;
	if (!present)
		return B_ENTRY_NOT_FOUND;

	BPositionIO* data = NULL;
	result = _CreateCachedData(coord, &data);
	if (result != B_OK)
		return result;

	ObjectDeleter<BPositionIO> dataDeleter(data);
	BBitmap* bitmap = BTranslationUtils::GetBitmap(data);
	if (bitmap == NULL) {
		// a file cut short (the network went away during the download)
		// would count as cached for good: it goes, and the next ask
		// downloads it again
		BPath path = _DeriveCachePath(coord);
		unlink(path.Path());
		return B_IO_ERROR;
	}

	bitmapHolderRef.SetTo(new(std::nothrow) BitmapHolder(bitmap), true);
	return bitmapHolderRef.IsSet() ? B_OK : B_NO_MEMORY;
}
// SPDX-SnippetEnd


status_t
PackageScreenshotRepository::_Init()
{
	fBaseDirectory.Unset();

	status_t result = StorageUtils::LocalWorkingDirectoryPath("screenshot_cache", fBaseDirectory);

	if (B_OK != result)
		HDERROR("unable to setup the cache directory");

	_CleanCache();

	return result;
}


/*! Gets all of the cached files and looks to see the last access on them. The
	most recent files are retained and the rest are deleted from the disk.
*/

status_t
PackageScreenshotRepository::_CleanCache()
{
	HDINFO("will clean the screenshot cache");
	// get all of the files and then order them by last accessed and then
	// delete the older ones.
	return StorageUtils::RemoveDirectoryContentsRetainingLatestFiles(fBaseDirectory,
		kMaxRetainedCachedScreenshots);
}


status_t
PackageScreenshotRepository::_DownloadToLocalFile(const ScreenshotCoordinate& coord,
	const BPath& path)
{
	const char* pathStr = path.Path();
	FILE* file = fopen(pathStr, "wb");

	if (file == NULL) {
		HDERROR("unable to open the screenshot file for writing at [%s]", pathStr);
		return B_IO_ERROR;
	}

	BFileIO outputDataStream(file, true); // takes ownership
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	status_t result = _WebApp()->RetrieveScreenshot(coord.DataServer(), coord.Code(),
		coord.Width(), coord.Height(), &outputDataStream);
	// SPDX-SnippetEnd

	if (result == B_OK)
		result = outputDataStream.Flush();

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// BFileIO has no Flush() of its own (BDataIO's does nothing), so the
	// end of the picture is still in the stdio buffer here. A listener that
	// reads the file at once (Appsolutely decodes it on this thread) must
	// find it whole.
	if (result == B_OK && fflush(file) != 0)
		result = B_IO_ERROR;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// a download that failed leaves no part of a file behind, which
	// would count as a cached screenshot from then on
	if (result != B_OK)
		unlink(pathStr);
	// SPDX-SnippetEnd

	if (result == B_OK)
		fListener->ScreenshotCached(coord);

	return result;
}


BPath
PackageScreenshotRepository::_DeriveCachePath(const ScreenshotCoordinate& coord) const
{
	BPath path(fBaseDirectory);
	path.Append(coord.CacheFilename());
	return path;
}


status_t
PackageScreenshotRepository::_CreateCachedData(const ScreenshotCoordinate& coord,
	BPositionIO** data)
{
	status_t result = B_OK;
	BPath path = _DeriveCachePath(coord);
	const char* pathStr = path.Path();
	FILE* file = fopen(pathStr, "rb");

	if (file == NULL) {
		HDERROR("unable to open the screenshot file for read at [%s]", pathStr);
		result = B_IO_ERROR;
	}

	if (result == B_OK)
		*data = new BFileIO(file, true); // takes ownership

	return result;
}


WebAppInterfaceRef
PackageScreenshotRepository::_WebApp()
{
	return fModel->WebApp();
}

