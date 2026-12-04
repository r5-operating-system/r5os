/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ODTTranslator.h"

#include <Catalog.h>

#include <document/Document.h>

#include <new>
#include <stdlib.h>
#include <string.h>

#include "DocumentText.h"
#include "EmbeddedPicture.h"
#include "ODT.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ODTTranslator"


#define ODT_IN_QUALITY			0.8
#define ODT_IN_CAPABILITY		0.6
#define ODT_OUT_QUALITY			0.8
#define ODT_OUT_CAPABILITY		0.6
#define R5DC_IN_QUALITY			0.5
#define R5DC_IN_CAPABILITY		0.5
#define R5DC_OUT_QUALITY		0.5
#define R5DC_OUT_CAPABILITY		0.6

// A document larger than this is not read into memory.
static const off_t kMaxSize = 256 * 1024 * 1024;


static const translation_format sInputFormats[] = {
	{
		ODT_FORMAT,
		B_TRANSLATOR_TEXT,
		ODT_IN_QUALITY,
		ODT_IN_CAPABILITY,
		ODT_MIME_TYPE,
		"OpenDocument text"
	},
	{
		BDocumentKit::R5_DOCUMENT_FORMAT,
		B_TRANSLATOR_TEXT,
		R5DC_IN_QUALITY,
		R5DC_IN_CAPABILITY,
		R5_DOCUMENT_MIME_TYPE,
		"R5 document"
	}
};

static const translation_format sOutputFormats[] = {
	{
		BDocumentKit::R5_DOCUMENT_FORMAT,
		B_TRANSLATOR_TEXT,
		R5DC_OUT_QUALITY,
		R5DC_OUT_CAPABILITY,
		R5_DOCUMENT_MIME_TYPE,
		"R5 document"
	},
	{
		ODT_FORMAT,
		B_TRANSLATOR_TEXT,
		ODT_OUT_QUALITY,
		ODT_OUT_CAPABILITY,
		ODT_MIME_TYPE,
		"OpenDocument text"
	},
	// The picture of the first page inside the file, for thumbnails
	{
		B_TRANSLATOR_BITMAP,
		B_TRANSLATOR_BITMAP,
		0.3,
		0.3,
		"image/x-be-bitmap",
		"Be Bitmap Format"
	}
};


ODTTranslator::ODTTranslator()
{
}


ODTTranslator::~ODTTranslator()
{
}


const char*
ODTTranslator::TranslatorName() const
{
	return B_TRANSLATE("OpenDocument text files");
}


const char*
ODTTranslator::TranslatorInfo() const
{
	return B_TRANSLATE("OpenDocument text translator");
}


int32
ODTTranslator::TranslatorVersion() const
{
	return ODT_TRANSLATOR_VERSION;
}


const translation_format*
ODTTranslator::InputFormats(int32* _count) const
{
	if (_count == NULL)
		return NULL;
	*_count = sizeof(sInputFormats) / sizeof(sInputFormats[0]);
	return sInputFormats;
}


const translation_format*
ODTTranslator::OutputFormats(int32* _count) const
{
	if (_count == NULL)
		return NULL;
	*_count = sizeof(sOutputFormats) / sizeof(sOutputFormats[0]);
	return sOutputFormats;
}


status_t
ODTTranslator::Identify(BPositionIO* source, const translation_format* format,
	BMessage* extension, translator_info* info, uint32 outType)
{
	if (source == NULL || info == NULL)
		return B_BAD_VALUE;
	if (outType == 0)
		outType = BDocumentKit::R5_DOCUMENT_FORMAT;

	uint8 head[128];
	source->Seek(0, SEEK_SET);
	ssize_t read = source->Read(head, sizeof(head));
	source->Seek(0, SEEK_SET);
	if (read < 0)
		return read;

	info->group = B_TRANSLATOR_TEXT;
	if (is_odt(head, read)) {
		if (outType != BDocumentKit::R5_DOCUMENT_FORMAT
			&& outType != B_TRANSLATOR_BITMAP)
			return B_NO_TRANSLATOR;
		info->type = ODT_FORMAT;
		info->quality = ODT_IN_QUALITY;
		info->capability = ODT_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("OpenDocument text"),
			sizeof(info->name));
		strlcpy(info->MIME, ODT_MIME_TYPE, sizeof(info->MIME));
		return B_OK;
	}
	if (outType == ODT_FORMAT && is_document_stream(*source)) {
		info->type = BDocumentKit::R5_DOCUMENT_FORMAT;
		info->quality = R5DC_IN_QUALITY;
		info->capability = R5DC_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("R5 document"), sizeof(info->name));
		strlcpy(info->MIME, R5_DOCUMENT_MIME_TYPE, sizeof(info->MIME));
		return B_OK;
	}
	return B_NO_TRANSLATOR;
}


status_t
ODTTranslator::Translate(BPositionIO* source, const translator_info* info,
	BMessage* extension, uint32 outType, BPositionIO* target)
{
	if (source == NULL || target == NULL)
		return B_BAD_VALUE;
	if (outType == 0)
		outType = BDocumentKit::R5_DOCUMENT_FORMAT;

	if (outType == B_TRANSLATOR_BITMAP) {
		static const char* const kPictures[] = {
			"Thumbnails/thumbnail.png",
			NULL
		};
		return embedded_picture_to_bitmap(source, kPictures, target);
	}

	BDocumentKit::page_setup setup;
	BDocumentKit::default_page_setup(&setup, false);
	BDocumentKit::character_attributes text;
	BDocumentKit::default_character_attributes(&text);
	BDocumentKit::BDocument document(setup, text);
	status_t status = document.InitCheck();
	if (status != B_OK)
		return status;

	if (outType == ODT_FORMAT) {
		if (!is_document_stream(*source))
			return B_NO_TRANSLATOR;
		status = document.Unflatten(source);
		if (status != B_OK)
			return status;
		return document_to_odt(document, *target, extension);
	}
	if (outType != BDocumentKit::R5_DOCUMENT_FORMAT)
		return B_NO_TRANSLATOR;

	off_t size = source->Seek(0, SEEK_END);
	source->Seek(0, SEEK_SET);
	if (size <= 0 || size > kMaxSize)
		return B_NO_TRANSLATOR;
	void* data = malloc(size);
	if (data == NULL)
		return B_NO_MEMORY;
	ssize_t read = source->Read(data, size);
	if (read != size) {
		free(data);
		return read < 0 ? (status_t)read : B_IO_ERROR;
	}
	if (!is_odt(data, size)) {
		free(data);
		return B_NO_TRANSLATOR;
	}
	status = odt_to_document(data, size, document, extension);
	free(data);
	if (status != B_OK)
		return status;
	return document.Flatten(target);
}


BTranslator*
make_nth_translator(int32 n, image_id you, uint32 flags, ...)
{
	if (n != 0)
		return NULL;
	return new(std::nothrow) ODTTranslator();
}
