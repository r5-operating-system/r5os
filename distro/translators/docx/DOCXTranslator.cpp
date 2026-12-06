/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DOCXTranslator.h"

#include <Catalog.h>

#include <document/Document.h>

#include <new>
#include <stdlib.h>
#include <string.h>

#include "DocumentConfigView.h"
#include "DocumentText.h"
#include "EmbeddedPicture.h"
#include "DOCX.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DOCXTranslator"


#define DOCX_IN_QUALITY			0.8
#define DOCX_IN_CAPABILITY		0.6
#define DOCX_OUT_QUALITY			0.8
#define DOCX_OUT_CAPABILITY		0.6
#define R5DC_IN_QUALITY			0.5
#define R5DC_IN_CAPABILITY		0.5
#define R5DC_OUT_QUALITY		0.5
#define R5DC_OUT_CAPABILITY		0.6

// A document larger than this is not read into memory.
static const off_t kMaxSize = 256 * 1024 * 1024;


static const translation_format sInputFormats[] = {
	{
		DOCX_FORMAT,
		B_TRANSLATOR_TEXT,
		DOCX_IN_QUALITY,
		DOCX_IN_CAPABILITY,
		DOCX_MIME_TYPE,
		"Word document"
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
		DOCX_FORMAT,
		B_TRANSLATOR_TEXT,
		DOCX_OUT_QUALITY,
		DOCX_OUT_CAPABILITY,
		DOCX_MIME_TYPE,
		"Word document"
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


// Default settings: the ones every Haiku text translator has.
static const TranSetting sDefaultSettings[] = {
	{ B_TRANSLATOR_EXT_HEADER_ONLY, TRAN_SETTING_BOOL, false },
	{ B_TRANSLATOR_EXT_DATA_ONLY, TRAN_SETTING_BOOL, false }
};


DOCXTranslator::DOCXTranslator()
	:
	BaseTranslator(B_TRANSLATE("Word documents"), B_TRANSLATE("Word document translator"),
		DOCX_TRANSLATOR_VERSION,
		sInputFormats, sizeof(sInputFormats) / sizeof(sInputFormats[0]),
		sOutputFormats, sizeof(sOutputFormats) / sizeof(sOutputFormats[0]),
		"DOCXTranslator_Settings",
		sDefaultSettings, sizeof(sDefaultSettings) / sizeof(sDefaultSettings[0]),
		B_TRANSLATOR_TEXT, BDocumentKit::R5_DOCUMENT_FORMAT)
{
}


DOCXTranslator::~DOCXTranslator()
{
}


static bool
is_docx_stream(BPositionIO& source)
{
	return is_docx(source);
}


status_t
DOCXTranslator::DerivedIdentify(BPositionIO* source,
	const translation_format* format, BMessage* extension,
	translator_info* info, uint32 outType)
{
	if (source == NULL || info == NULL)
		return B_BAD_VALUE;
	if (outType == 0)
		outType = BDocumentKit::R5_DOCUMENT_FORMAT;

	info->group = B_TRANSLATOR_TEXT;
	if (is_docx_stream(*source)) {
		if (outType != BDocumentKit::R5_DOCUMENT_FORMAT
			&& outType != B_TRANSLATOR_BITMAP)
			return B_NO_TRANSLATOR;
		info->type = DOCX_FORMAT;
		info->quality = DOCX_IN_QUALITY;
		info->capability = DOCX_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("Word document"), sizeof(info->name));
		strlcpy(info->MIME, DOCX_MIME_TYPE, sizeof(info->MIME));
		return B_OK;
	}
	if (outType == DOCX_FORMAT && is_document_stream(*source)) {
		info->type = BDocumentKit::R5_DOCUMENT_FORMAT;
		info->quality = R5DC_IN_QUALITY;
		info->capability = R5DC_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("R5 document"), sizeof(info->name));
		strlcpy(info->MIME, R5_DOCUMENT_MIME_TYPE, sizeof(info->MIME));
		return B_OK;
	}
	return B_NO_TRANSLATOR;
}


static status_t
translate_document(BPositionIO* source, uint32 inType, BMessage* extension,
	uint32 outType, BPositionIO* target)
{
	if (outType == B_TRANSLATOR_BITMAP) {
		static const char* const kPictures[] = {
			"docProps/thumbnail.jpeg",
			"docProps/thumbnail.jpg",
			"docProps/thumbnail.png",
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

	switch (inType) {
		case BDocumentKit::R5_DOCUMENT_FORMAT:
		{
			if (outType != DOCX_FORMAT)
				return B_NO_TRANSLATOR;
			source->Seek(0, SEEK_SET);
			status = document.Unflatten(source);
			if (status != B_OK)
				return status;
			return document_to_docx(document, *target, extension);
		}

		case DOCX_FORMAT:
		{
			if (outType != BDocumentKit::R5_DOCUMENT_FORMAT)
				return B_NO_TRANSLATOR;
			off_t size = 0;
			status = source->GetSize(&size);
			if (status != B_OK)
				return status;
			if (size <= 0 || size > kMaxSize)
				return B_NO_TRANSLATOR;
			void* data = malloc(size);
			if (data == NULL)
				return B_NO_MEMORY;
			ssize_t read = source->ReadAt(0, data, size);
			if (read != size) {
				free(data);
				return read < 0 ? static_cast<status_t>(read) : B_IO_ERROR;
			}
			status = docx_to_document(data, size, document, extension);
			free(data);
			if (status != B_OK)
				return status;
			return document.Flatten(target);
		}

		default:
			return B_NO_TRANSLATOR;
	}
}


status_t
DOCXTranslator::DerivedTranslate(BPositionIO* source,
	const translator_info* info, BMessage* extension, uint32 outType,
	BPositionIO* target, int32 baseType)
{
	if (source == NULL || target == NULL)
		return B_BAD_VALUE;
	if (outType == 0)
		outType = BDocumentKit::R5_DOCUMENT_FORMAT;

	// The type Identify() found; the data is looked at only without it.
	uint32 inType = 0;
	if (info != NULL)
		inType = info->type;
	else if (is_docx_stream(*source))
		inType = DOCX_FORMAT;
	else if (is_document_stream(*source))
		inType = BDocumentKit::R5_DOCUMENT_FORMAT;

	// A broken file must not end the application that asked.
	try {
		return translate_document(source, inType, extension, outType, target);
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


BView*
DOCXTranslator::NewConfigView(TranslatorSettings* settings)
{
	if (settings != NULL)
		settings->Release();
	return new(std::nothrow) DocumentConfigView(B_TRANSLATE("Word document translator"),
		DOCX_TRANSLATOR_VERSION, B_TRANSLATE("Uses pugixml and miniz (MIT)."));
}


BTranslator*
make_nth_translator(int32 n, image_id you, uint32 flags, ...)
{
	if (n != 0)
		return NULL;
	return new(std::nothrow) DOCXTranslator();
}
