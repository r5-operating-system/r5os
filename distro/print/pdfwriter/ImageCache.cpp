/*

Image Cache.

Copyright (c) 2003 OpenBeOS. 

Author: 
	Michael Pfeiffer
	
Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

*/
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#include <unistd.h>
#include <Debug.h>
#include <OS.h>

#include "Report.h"
#include "ImageCache.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Directory.h>
#include <FindDirectory.h>
#include <OS.h>
#include <Path.h>
#include <sys/stat.h>
// SPDX-SnippetEnd
#include "Image.h"
#include "Mask.h"

const char* kTemporaryPath =   "/tmp/PDFWriter";
const char* kCachePath =  NULL;
const char* kImagePathPrefix = NULL;
const char* kMaskPathPrefix = NULL;

// Implementation of ImageCache

ImageCache::ImageCache() 
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// R5: print_server runs this as uid 0 for every account. A folder of
	// its own in the system's temporary folder, made new here (never one
	// that was already there, so not a link someone left) and mode 0700,
	// keeps one account's pictures from the others.
	BString path;
	BPath temp;
	if (find_directory(B_SYSTEM_TEMP_DIRECTORY, &temp) == B_OK) {
		BDirectory tempDir(temp.Path());
		for (int32 i = 0; i < 100 && path.Length() == 0; i++) {
			BString name;
			name.SetToFormat("PDFWriter-%" B_PRId32 "-%" B_PRId64 "-%" B_PRId32,
				find_thread(NULL), system_time(), i);
			BDirectory folder;
			if (tempDir.CreateDirectory(name.String(), &folder) == B_OK) {
				folder.SetPermissions(S_IRWXU);
				BPath made(&tempDir, name.String());
				path = made.Path();
			}
		}
	}
	if (path.Length() == 0)
		path = temp.InitCheck() == B_OK ? temp.Path() : "/tmp";
	kCachePath = strdup(path.String());
// SPDX-SnippetEnd

	BString path2(path);
	path += "/Image";
	kImagePathPrefix = strdup(path.String());
	path2 += "/Mask";
	kMaskPathPrefix = strdup(path2.String());
}

ImageCache::~ImageCache() {
	rmdir(kCachePath);
	free((void*)kCachePath);
	free((void*)kImagePathPrefix);
	free((void*)kMaskPathPrefix);
}

void ImageCache::Flush() {
	fImageCache.MakeEmpty();
	fMaskCache.MakeEmpty();
}

void ImageCache::NextPass() {
	fImageCache.NextPass();
	fMaskCache.NextPass();
}

int ImageCache::GetImage(PDF* pdf, BBitmap* bitmap, int mask) {
	ImageDescription desc(pdf, bitmap, mask);
	CacheItem* item = fImageCache.Find(&desc);
	Image* image = dynamic_cast<Image*>(item);
	if (image) {
		return image->ImageID();
	}
	REPORT(kError, -1, "Image cache could not find image. Please make sure to have enough disk space available.");
	return -1;
}

int ImageCache::GetMask(PDF* pdf, const char* mask, int length, int width, int height, int bpc) {
	MaskDescription desc(pdf, mask, length, width, height, bpc);
	CacheItem* item = fMaskCache.Find(&desc);
	Mask* image = dynamic_cast<Mask*>(item);
	if (image) {
		return image->ImageID();
	}
	REPORT(kError, -1, "Mask cache could not find image. Please make sure to have enough disk space available.");
	return -1;
}


