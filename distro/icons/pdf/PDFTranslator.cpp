/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * A page of a PDF file as a picture (B_TRANSLATOR_BITMAP), on PDFium
 * (BSD-3-Clause, distro/pdfium). The first page unless the caller asks for
 * another with B_TRANSLATOR_EXT_DOCUMENT_INDEX, as Haiku's TIFF translator
 * does; the number of pages comes back as B_TRANSLATOR_EXT_DOCUMENT_COUNT.
 * The thumbnailer, Quick Preview and ShowImage get PDF pages this way
 * (docs/design/TRACKER-2027.md, section 4). The red PDF label on a
 * thumbnail is drawn by the thumbnailer, not here.
 */


#include <Autolock.h>
#include <Bitmap.h>
#include <BitmapStream.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Message.h>
#include <Path.h>
#include <R5Icons.h>
#include <TranslatorAddOn.h>
#include <TranslatorFormats.h>
#include <Translator.h>

#include <algorithm>
#include <new>
#include <string.h>

#include <fpdfview.h>


#define PDF_TRANSLATOR_VERSION	B_TRANSLATION_MAKE_VERSION(1, 0, 0)
#define PDF_FORMAT				'PDF '

// The longer side of a page, in pixels, when the caller asks for no size.
static const float kPageSide = 1024.0f;
// No picture larger than this is made.
static const int32 kMaxSide = 8192;
// Where "%PDF-" is looked for: readers accept bytes before the header, in
// the first kilobyte.
static const ssize_t kHeaderSearch = 1024;


static const translation_format sInputFormats[] = {
	{ PDF_FORMAT, B_TRANSLATOR_BITMAP, 0.4, 0.5, "application/pdf",
		"PDF document" }
};

static const translation_format sOutputFormats[] = {
	{ B_TRANSLATOR_BITMAP, B_TRANSLATOR_BITMAP, 0.4, 0.4, "image/x-be-bitmap",
		"Be Bitmap Format" }
};


// PDFium is not thread safe: one call at a time in this team.
static BLocker sPDFiumLock("PDFium");
static bool sPDFiumReady = false;


static void
init_pdfium()
{
	if (sPDFiumReady)
		return;

	// The fonts a PDF names but does not embed come from the font folders
	// of the system and the person.
	static const directory_which kFontDirectories[] = {
		B_USER_NONPACKAGED_FONTS_DIRECTORY,
		B_USER_FONTS_DIRECTORY,
		B_SYSTEM_NONPACKAGED_FONTS_DIRECTORY,
		B_SYSTEM_FONTS_DIRECTORY
	};
	static const int32 kFontDirectoryCount
		= sizeof(kFontDirectories) / sizeof(kFontDirectories[0]);
	static BPath sPaths[kFontDirectoryCount];
	static const char* sFontPaths[kFontDirectoryCount + 1];
	int32 count = 0;
	for (int32 i = 0; i < kFontDirectoryCount; i++) {
		if (find_directory(kFontDirectories[i], &sPaths[i]) == B_OK)
			sFontPaths[count++] = sPaths[i].Path();
	}
	sFontPaths[count] = NULL;

	FPDF_LIBRARY_CONFIG config;
	memset(&config, 0, sizeof(config));
	config.version = 2;
	config.m_pUserFontPaths = sFontPaths;
	FPDF_InitLibraryWithConfig(&config);
	sPDFiumReady = true;
}


static bool
looks_like_pdf(BPositionIO* source)
{
	char head[kHeaderSearch];
	ssize_t size = source->ReadAt(0, head, sizeof(head));
	if (size < 8)
		return false;
	for (ssize_t i = 0; i + 5 <= size; i++) {
		if (memcmp(head + i, "%PDF-", 5) == 0)
			return true;
	}
	return false;
}


// PDFium reads the file through the translator's stream, a block at a
// time, so a large PDF is not read into memory first.
static int
read_block(void* param, unsigned long position, unsigned char* buffer,
	unsigned long size)
{
	BPositionIO* source = static_cast<BPositionIO*>(param);
	ssize_t read = source->ReadAt(position, buffer, size);
	return read == (ssize_t)size ? 1 : 0;
}


class PDFDocument {
public:
	PDFDocument(BPositionIO* source)
		:
		fDocument(NULL)
	{
		off_t size = 0;
		if (source->GetSize(&size) != B_OK || size <= 0)
			return;
		memset(&fAccess, 0, sizeof(fAccess));
		fAccess.m_FileLen = size;
		fAccess.m_GetBlock = read_block;
		fAccess.m_Param = source;
		fDocument = FPDF_LoadCustomDocument(&fAccess, NULL);
	}

	~PDFDocument()
	{
		if (fDocument != NULL)
			FPDF_CloseDocument(fDocument);
	}

	FPDF_DOCUMENT Document() const { return fDocument; }

private:
	FPDF_FILEACCESS	fAccess;
	FPDF_DOCUMENT	fDocument;
};


// Identify() with a page index opens the document to check the page, and
// the roster calls Translate() with the same stream right after it. The
// document opened by Identify() is kept for that one Translate(), so the
// PDF is parsed once. It is used only for the same stream object with the
// same size and the same first and last bytes; it reads through the
// stream it is given, never through a stale one. Called with sPDFiumLock.
struct CachedDocument {
	PDFDocument*	document;
	BPositionIO*	source;
	off_t			size;
	uint64			print;
};
static CachedDocument sCached = { NULL, NULL, 0, 0 };
static const ssize_t kPrintBlock = 4096;


static uint64
fingerprint(BPositionIO* source, off_t size)
{
	uint64 hash = 1469598103934665603ULL;
	uint8 block[kPrintBlock];
	off_t positions[2] = { 0, std::max((off_t)0, size - kPrintBlock) };
	for (int32 p = 0; p < 2; p++) {
		ssize_t read = source->ReadAt(positions[p], block, sizeof(block));
		for (ssize_t i = 0; i < read; i++) {
			hash ^= block[i];
			hash *= 1099511628211ULL;
		}
	}
	return hash;
}


static void
drop_cached_document()
{
	delete sCached.document;
	sCached.document = NULL;
	sCached.source = NULL;
}


// Takes the kept document when it belongs to this stream, else NULL. The
// caller owns it then.
static PDFDocument*
take_cached_document(BPositionIO* source)
{
	if (sCached.document == NULL || sCached.source != source)
		return NULL;
	off_t size = 0;
	if (source->GetSize(&size) != B_OK || size != sCached.size
		|| fingerprint(source, size) != sCached.print) {
		drop_cached_document();
		return NULL;
	}
	PDFDocument* document = sCached.document;
	sCached.document = NULL;
	sCached.source = NULL;
	return document;
}


static void
keep_document(PDFDocument* document, BPositionIO* source)
{
	drop_cached_document();
	off_t size = 0;
	if (source->GetSize(&size) != B_OK) {
		delete document;
		return;
	}
	sCached.document = document;
	sCached.source = source;
	sCached.size = size;
	sCached.print = fingerprint(source, size);
}


// The page the caller asks for (1 is the first), checked against the
// document, and the number of pages added to the extension.
static status_t
page_index(FPDF_DOCUMENT document, BMessage* extension, int32* _index)
{
	int32 count = FPDF_GetPageCount(document);
	if (count < 1)
		return B_NO_TRANSLATOR;
	int32 index = 1;
	if (extension != NULL) {
		if (extension->FindInt32(B_TRANSLATOR_EXT_DOCUMENT_INDEX, &index)
				!= B_OK) {
			index = 1;
		}
		if (index < 1 || index > count)
			return B_NO_TRANSLATOR;
		extension->RemoveName(B_TRANSLATOR_EXT_DOCUMENT_COUNT);
		extension->AddInt32(B_TRANSLATOR_EXT_DOCUMENT_COUNT, count);
	}
	*_index = index;
	return B_OK;
}


// The longer side the caller asks for (R5_TRANSLATOR_EXT_MAX_SIDE), for a
// thumbnail; otherwise kPageSide.
static float
page_side(BMessage* extension)
{
	int32 side;
	if (extension != NULL
		&& extension->FindInt32(R5_TRANSLATOR_EXT_MAX_SIDE, &side) == B_OK
		&& side >= 16 && side < kPageSide) {
		return side;
	}
	return kPageSide;
}


static BBitmap*
render_page(FPDF_DOCUMENT document, int32 index, float side)
{
	FS_SIZEF size;
	if (!FPDF_GetPageSizeByIndexF(document, index - 1, &size)
		|| !(size.width > 0) || !(size.height > 0)) {
		return NULL;
	}
	float scale = side / std::max(size.width, size.height);
	int32 width = std::clamp((int32)(size.width * scale + 0.5f), (int32)1,
		kMaxSide);
	int32 height = std::clamp((int32)(size.height * scale + 0.5f), (int32)1,
		kMaxSide);

	FPDF_PAGE page = FPDF_LoadPage(document, index - 1);
	if (page == NULL)
		return NULL;

	BBitmap* bitmap = new(std::nothrow) BBitmap(BRect(0, 0, width - 1,
		height - 1), B_RGBA32);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
		delete bitmap;
		FPDF_ClosePage(page);
		return NULL;
	}

	// B_RGBA32 is B, G, R, A in memory: PDFium's BGRA. PDFium draws into
	// the bitmap's own bits.
	FPDF_BITMAP target = FPDFBitmap_CreateEx(width, height, FPDFBitmap_BGRA,
		bitmap->Bits(), bitmap->BytesPerRow());
	if (target == NULL) {
		delete bitmap;
		FPDF_ClosePage(page);
		return NULL;
	}
	// A page is white paper.
	FPDFBitmap_FillRect(target, 0, 0, width, height, 0xFFFFFFFF);
	FPDF_RenderPageBitmap(target, page, 0, 0, width, height, 0, FPDF_ANNOT);
	FPDFBitmap_Destroy(target);
	FPDF_ClosePage(page);

	// The page is opaque, whatever PDFium left in the alpha byte.
	uint8* bits = (uint8*)bitmap->Bits();
	for (int32 y = 0; y < height; y++) {
		uint8* row = bits + y * bitmap->BytesPerRow();
		for (int32 x = 0; x < width; x++)
			row[x * 4 + 3] = 255;
	}
	return bitmap;
}


static status_t
write_bitmap(BBitmap* bitmap, BPositionIO* target)
{
	BBitmapStream stream(bitmap);
	off_t size = stream.Size();
	stream.Seek(0, SEEK_SET);
	status_t status = B_OK;
	char buffer[16384];
	for (off_t done = 0; done < size && status == B_OK;) {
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
	return status;
}


class PDFTranslator : public BTranslator {
public:
								PDFTranslator() {}

	virtual	const char*			TranslatorName() const
									{ return "PDF pages"; }
	virtual	const char*			TranslatorInfo() const
									{ return "A page of a PDF document as a "
										"picture, drawn by PDFium"; }
	virtual	int32				TranslatorVersion() const
									{ return PDF_TRANSLATOR_VERSION; }

	virtual	const translation_format* InputFormats(int32* _count) const;
	virtual	const translation_format* OutputFormats(int32* _count) const;

	virtual	status_t			Identify(BPositionIO* source,
									const translation_format* format,
									BMessage* extension, translator_info* info,
									uint32 outType);
	virtual	status_t			Translate(BPositionIO* source,
									const translator_info* info,
									BMessage* extension, uint32 outType,
									BPositionIO* target);

protected:
	virtual						~PDFTranslator() {}
};


const translation_format*
PDFTranslator::InputFormats(int32* _count) const
{
	if (_count == NULL)
		return NULL;
	*_count = sizeof(sInputFormats) / sizeof(sInputFormats[0]);
	return sInputFormats;
}


const translation_format*
PDFTranslator::OutputFormats(int32* _count) const
{
	if (_count == NULL)
		return NULL;
	*_count = sizeof(sOutputFormats) / sizeof(sOutputFormats[0]);
	return sOutputFormats;
}


status_t
PDFTranslator::Identify(BPositionIO* source, const translation_format* format,
	BMessage* extension, translator_info* info, uint32 outType)
{
	if (source == NULL || info == NULL)
		return B_BAD_VALUE;
	if (outType != 0 && outType != B_TRANSLATOR_BITMAP)
		return B_NO_TRANSLATOR;
	if (!looks_like_pdf(source))
		return B_NO_TRANSLATOR;

	// Only a caller that asks about pages gets the document opened here;
	// a plain Identify stays a look at the header.
	if (extension != NULL
		&& extension->HasInt32(B_TRANSLATOR_EXT_DOCUMENT_INDEX)) {
		BAutolock locker(sPDFiumLock);
		init_pdfium();
		PDFDocument* document = new(std::nothrow) PDFDocument(source);
		if (document == NULL || document->Document() == NULL) {
			delete document;
			return B_NO_TRANSLATOR;
		}
		int32 index;
		status_t status = page_index(document->Document(), extension, &index);
		if (status != B_OK) {
			delete document;
			return status;
		}
		keep_document(document, source);
	}

	info->type = PDF_FORMAT;
	info->group = B_TRANSLATOR_BITMAP;
	info->quality = 0.4;
	info->capability = 0.5;
	strlcpy(info->name, "PDF document", sizeof(info->name));
	strlcpy(info->MIME, "application/pdf", sizeof(info->MIME));
	return B_OK;
}


status_t
PDFTranslator::Translate(BPositionIO* source, const translator_info* info,
	BMessage* extension, uint32 outType, BPositionIO* target)
{
	if (source == NULL || target == NULL)
		return B_BAD_VALUE;
	if (outType != 0 && outType != B_TRANSLATOR_BITMAP)
		return B_NO_TRANSLATOR;
	if (!looks_like_pdf(source))
		return B_NO_TRANSLATOR;

	BBitmap* bitmap = NULL;
	{
		BAutolock locker(sPDFiumLock);
		init_pdfium();
		PDFDocument* document = take_cached_document(source);
		if (document == NULL)
			document = new(std::nothrow) PDFDocument(source);
		if (document == NULL || document->Document() == NULL) {
			delete document;
			return B_NO_TRANSLATOR;
		}
		int32 index;
		status_t status = page_index(document->Document(), extension, &index);
		if (status == B_OK) {
			bitmap = render_page(document->Document(), index,
				page_side(extension));
		}
		delete document;
		if (status != B_OK)
			return status;
	}
	if (bitmap == NULL)
		return B_NO_TRANSLATOR;

	status_t status = write_bitmap(bitmap, target);
	delete bitmap;
	return status;
}


BTranslator*
make_nth_translator(int32 n, image_id you, uint32 flags, ...)
{
	if (n != 0)
		return NULL;
	return new(std::nothrow) PDFTranslator();
}
