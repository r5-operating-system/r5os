/*
 * Copyright 2004-2005, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "RTFTranslator.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5 (Writan review 6.5): new(std::nothrow).
#include <new>
// SPDX-SnippetEnd

#include <Catalog.h>

#include "ConfigView.h"
#include "RTF.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

#include <document/Document.h>

#include "DocumentRTF.h"
#include "DocumentText.h"
	// R5: every conversion goes through a Document Kit document; the old
	// convert.cpp is no longer built.
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RTFTranslator"

#define READ_BUFFER_SIZE 2048
#define DATA_BUFFER_SIZE 64


#define TEXT_IN_QUALITY 0.4
#define TEXT_IN_CAPABILITY 0.6

#define STXT_IN_QUALITY 0.5
#define STXT_IN_CAPABILITY 0.5

#define RTF_OUT_QUALITY RTF_IN_QUALITY
#define RTF_OUT_CAPABILITY RTF_IN_CAPABILITY

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The base format of the Document Kit; the R5 document translators own it,
// so RTF only offers it as a fair choice.
#define R5DC_IN_QUALITY 0.5
#define R5DC_IN_CAPABILITY 0.5
#define R5DC_OUT_QUALITY 0.5
#define R5DC_OUT_CAPABILITY 0.6
// SPDX-SnippetEnd

// The input formats that this translator supports.
static const translation_format sInputFormats[] = {
	{
		RTF_TEXT_FORMAT,
		B_TRANSLATOR_TEXT,
		RTF_IN_QUALITY,
		RTF_IN_CAPABILITY,
		"text/rtf",
		"RichTextFormat file"
	},
	{
		B_TRANSLATOR_TEXT,
		B_TRANSLATOR_TEXT,
		TEXT_IN_QUALITY,
		TEXT_IN_CAPABILITY,
		"text/plain",
		"Plain text file"
	},
	{
		B_STYLED_TEXT_FORMAT,
		B_TRANSLATOR_TEXT,
		STXT_IN_QUALITY,
		STXT_IN_CAPABILITY,
		"text/x-vnd.Be-stxt",
		"Be styled text file"
	},
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	{
		BDocumentKit::R5_DOCUMENT_FORMAT,
		B_TRANSLATOR_TEXT,
		R5DC_IN_QUALITY,
		R5DC_IN_CAPABILITY,
		R5_DOCUMENT_MIME_TYPE,
		"R5 document"
	}
// SPDX-SnippetEnd
};

// The output formats that this translator supports.
static const translation_format sOutputFormats[] = {
	{
		B_TRANSLATOR_TEXT,
		B_TRANSLATOR_TEXT,
		TEXT_OUT_QUALITY,
		TEXT_OUT_CAPABILITY,
		"text/plain",
		"Plain text file"
	},
	{
		B_STYLED_TEXT_FORMAT,
		B_TRANSLATOR_TEXT,
		STXT_OUT_QUALITY,
		STXT_OUT_CAPABILITY,
		"text/x-vnd.Be-stxt",
		"Be styled text file"
	},
	{
		RTF_TEXT_FORMAT,
		B_TRANSLATOR_TEXT,
		RTF_OUT_QUALITY,
		RTF_OUT_CAPABILITY,
		"text/rtf",
		"RichTextFormat file"
	},
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	{
		BDocumentKit::R5_DOCUMENT_FORMAT,
		B_TRANSLATOR_TEXT,
		R5DC_OUT_QUALITY,
		R5DC_OUT_CAPABILITY,
		R5_DOCUMENT_MIME_TYPE,
		"R5 document"
	}
// SPDX-SnippetEnd
};


RTFTranslator::RTFTranslator()
{
	char info[256];
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Review 3.14: a long translation is cut, not written past the end.
	snprintf(info, sizeof(info),
		B_TRANSLATE("Rich Text Format translator v%d.%d.%d %s"),
		static_cast<int>(B_TRANSLATION_MAJOR_VERSION(RTF_TRANSLATOR_VERSION)),
		static_cast<int>(B_TRANSLATION_MINOR_VERSION(RTF_TRANSLATOR_VERSION)),
		static_cast<int>(B_TRANSLATION_REVISION_VERSION(
			RTF_TRANSLATOR_VERSION)),
		__DATE__);
	// SPDX-SnippetEnd

	fInfo = strdup(info);
}


RTFTranslator::~RTFTranslator()
{
	free(fInfo);
}


const char *
RTFTranslator::TranslatorName() const
{
	return B_TRANSLATE("RTF text files");
}


const char *
RTFTranslator::TranslatorInfo() const
{
	return B_TRANSLATE("Rich Text Format translator");
}


int32
RTFTranslator::TranslatorVersion() const
{
	return RTF_TRANSLATOR_VERSION;
}


const translation_format *
RTFTranslator::InputFormats(int32 *_outCount) const
{
	if (_outCount == NULL)
		return NULL;

	*_outCount = sizeof(sInputFormats) / sizeof(translation_format);
	return sInputFormats;
}


const translation_format *
RTFTranslator::OutputFormats(int32 *_outCount) const
{
	// Review 3.9
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (_outCount == NULL)
		return NULL;
	// SPDX-SnippetEnd
	*_outCount = sizeof(sOutputFormats) / sizeof(translation_format);
	return sOutputFormats;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// R5 (Writan round 1): every conversion goes through a Document Kit
// document, so RTF reads \u text, paragraph formats and highlight, and RTF
// is written with \u instead of raw UTF-8. The base format R5DC is read and
// written too.


static bool
is_styled_text(BPositionIO* stream)
{
	TranslatorStyledTextStreamHeader header;
	stream->Seek(0, SEEK_SET);
	ssize_t read = stream->Read(&header, sizeof(header));
	stream->Seek(0, SEEK_SET);
	if (read != (ssize_t)sizeof(header))
		return false;
	swap_data(B_UINT32_TYPE, &header, sizeof(header), B_SWAP_BENDIAN_TO_HOST);
	return header.header.magic == B_STYLED_TEXT_FORMAT
		&& header.header.header_size == (int32)sizeof(header)
		&& header.header.data_size == 0
		&& header.version == 100;
}


/*!	Review 4.21: a file that is not text, such as a picture, a PDF or a
	program, is not offered as plain text. Its first 4 KB hold no NUL and
	no control character other than a tab, a line break or a form feed.
*/
static bool
is_plain_text(BPositionIO* stream)
{
	uint8 buffer[4096];
	stream->Seek(0, SEEK_SET);
	ssize_t read = stream->Read(buffer, sizeof(buffer));
	stream->Seek(0, SEEK_SET);
	if (read < 0)
		return false;
	if (read >= 5 && memcmp(buffer, "%PDF-", 5) == 0)
		return false;
	for (ssize_t i = 0; i < read; i++) {
		uint8 c = buffer[i];
		if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r' && c != '\f')
			|| c == 0x7f)
			return false;
	}
	return true;
}


status_t
RTFTranslator::Identify(BPositionIO *stream,
	const translation_format *format, BMessage *ioExtension,
	translator_info *info, uint32 outType)
{
	// Review 3.9
	if (stream == NULL || info == NULL)
		return B_BAD_VALUE;
	if (!outType)
		outType = B_TRANSLATOR_TEXT;
	else if (outType != B_TRANSLATOR_TEXT && outType != B_STYLED_TEXT_FORMAT
		&& outType != RTF_TEXT_FORMAT
		&& outType != BDocumentKit::R5_DOCUMENT_FORMAT)
		return B_NO_TRANSLATOR;

	RTF::Parser parser(*stream);
	if (parser.Identify() == B_OK) {
		// Source data is RTF: to plain text, styled text, RTF or R5DC.
		info->type = RTF_TEXT_FORMAT;
		info->group = B_TRANSLATOR_TEXT;
		info->quality = RTF_IN_QUALITY;
		info->capability = RTF_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("RichTextFormat file"),
			sizeof(info->name));
		strcpy(info->MIME, "text/rtf");
		return B_OK;
	}

	// Not RTF: only to RTF.
	if (outType != RTF_TEXT_FORMAT)
		return B_NO_TRANSLATOR;

	info->group = B_TRANSLATOR_TEXT;
	if (is_document_stream(*stream)) {
		info->type = BDocumentKit::R5_DOCUMENT_FORMAT;
		info->quality = R5DC_IN_QUALITY;
		info->capability = R5DC_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("R5 document"), sizeof(info->name));
		strcpy(info->MIME, R5_DOCUMENT_MIME_TYPE);
	} else if (is_styled_text(stream)) {
		info->type = B_STYLED_TEXT_FORMAT;
		info->quality = STXT_IN_QUALITY;
		info->capability = STXT_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("Be styled text file"),
			sizeof(info->name));
		strcpy(info->MIME, "text/x-vnd.Be-stxt");
	} else if (is_plain_text(stream)) {
		info->type = B_TRANSLATOR_TEXT;
		info->quality = TEXT_IN_QUALITY;
		info->capability = TEXT_IN_CAPABILITY;
		strlcpy(info->name, B_TRANSLATE("Plain text file"),
			sizeof(info->name));
		strcpy(info->MIME, "text/plain");
	} else
		return B_NO_TRANSLATOR;
	return B_OK;
}


status_t
RTFTranslator::Translate(BPositionIO *source,
	const translator_info *inInfo, BMessage *ioExtension,
	uint32 outType, BPositionIO *target)
{
	if (target == NULL || source == NULL || inInfo == NULL)
		return B_BAD_VALUE;

	if (!outType)
		outType = B_TRANSLATOR_TEXT;
	if (outType != B_TRANSLATOR_TEXT && outType != B_STYLED_TEXT_FORMAT
		&& outType != RTF_TEXT_FORMAT
		&& outType != BDocumentKit::R5_DOCUMENT_FORMAT)
		return B_NO_TRANSLATOR;

	BDocumentKit::page_setup setup;
	BDocumentKit::default_page_setup(&setup, false);
	BDocumentKit::character_attributes text;
	BDocumentKit::default_character_attributes(&text);
	BDocumentKit::BDocument document(setup, text);
	status_t status = document.InitCheck();
	if (status != B_OK)
		return status;

	source->Seek(0, SEEK_SET);
	if (strncmp(inInfo->MIME, "text/rtf", 8) == 0
		|| inInfo->type == RTF_TEXT_FORMAT) {
		RTF::Parser parser(*source);
		RTF::Header header;
		status = parser.Parse(header);
		if (status == B_OK)
			status = rtf_to_document(header, document);
		if (status != B_OK)
			return status;
		if (outType == RTF_TEXT_FORMAT) {
			source->Seek(0, SEEK_SET);
			return copy_stream(*source, *target);
		}
		return write_document(document, outType, *target);
	}

	if (outType != RTF_TEXT_FORMAT)
		return B_NO_TRANSLATOR;
	if (inInfo->type == BDocumentKit::R5_DOCUMENT_FORMAT)
		status = document.Unflatten(source);
	else if (inInfo->type == B_STYLED_TEXT_FORMAT)
		status = read_styled_text(*source, document);
	else if (inInfo->type == B_TRANSLATOR_TEXT)
		status = read_plain_text(*source, document);
	else
		return B_BAD_VALUE;
	if (status != B_OK)
		return status;
	return document_to_rtf(document, *target);
}
// SPDX-SnippetEnd


status_t
RTFTranslator::MakeConfigurationView(BMessage *ioExtension, BView **_view,
	BRect *_extent)
{
	if (_view == NULL || _extent == NULL)
		return B_BAD_VALUE;

	// Review 6.5: no exception when memory runs out.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BView *view = new(std::nothrow) ConfigView(BRect(0, 0, 225, 175));
	// SPDX-SnippetEnd
	if (view == NULL)
		return BTranslator::MakeConfigurationView(ioExtension, _view, _extent);

	*_view = view;
	*_extent = view->Bounds();
	return B_OK;
}


//	#pragma mark -


BTranslator *
make_nth_translator(int32 n, image_id you, uint32 flags, ...)
{
	if (n != 0)
		return NULL;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return new(std::nothrow) RTFTranslator();
	// SPDX-SnippetEnd
}

