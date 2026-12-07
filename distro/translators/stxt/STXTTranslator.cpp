/*
 * Copyright 2002-2009, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Wilber
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "STXTTranslator.h"
#include "STXTView.h"

#include <Catalog.h>
#include <CharacterSet.h>
#include <CharacterSetRoster.h>
#include <MimeType.h>
#include <String.h>
#include <TextEncoding.h>
#include <UTF8.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <AutoDeleter.h>
#include <DataIO.h>

#include <document/Document.h>
#include <document/DocumentLimits.h>

#include "DocumentText.h"

#include <unicode/ucnv.h>
// SPDX-SnippetEnd

#include <algorithm>
#include <new>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <syslog.h>
// TEMPORARY (r5-stxt-debug): remove after one debug run
// SPDX-SnippetEnd


using namespace BPrivate;
using namespace std;

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "STXTTranslator"

#define READ_BUFFER_SIZE 32768
#define DATA_BUFFER_SIZE 8192

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// R5 (Writan round 1): the base format of the Document Kit, read into plain
// and styled text and written from them.
#define R5DC_IN_QUALITY 0.6
#define R5DC_IN_CAPABILITY 0.5
#define R5DC_OUT_QUALITY 0.4
#define R5DC_OUT_CAPABILITY 0.5
// SPDX-SnippetEnd

// The input formats that this translator supports.
static const translation_format sInputFormats[] = {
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
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5 (Writan round 1): the base format of the Document Kit.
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
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5 (Writan round 1): the base format of the Document Kit.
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

// Default settings for the Translator
static const TranSetting sDefaultSettings[] = {
	{B_TRANSLATOR_EXT_HEADER_ONLY, TRAN_SETTING_BOOL, false},
	{B_TRANSLATOR_EXT_DATA_ONLY, TRAN_SETTING_BOOL, false}
};

const uint32 kNumInputFormats = sizeof(sInputFormats) / sizeof(translation_format);
const uint32 kNumOutputFormats = sizeof(sOutputFormats) / sizeof(translation_format);
const uint32 kNumDefaultSettings = sizeof(sDefaultSettings) / sizeof(TranSetting);

// ---------------------------------------------------------------
// make_nth_translator
//
// Creates a STXTTranslator object to be used by BTranslatorRoster
//
// Preconditions:
//
// Parameters: n,		The translator to return. Since
//						STXTTranslator only publishes one
//						translator, it only returns a
//						STXTTranslator if n == 0
//
//             you, 	The image_id of the add-on that
//						contains code (not used).
//
//             flags,	Has no meaning yet, should be 0.
//
// Postconditions:
//
// Returns: NULL if n is not zero,
//          a new STXTTranslator if n is zero
// ---------------------------------------------------------------
BTranslator *
make_nth_translator(int32 n, image_id you, uint32 flags, ...)
{
	if (!n)
		return new (std::nothrow) STXTTranslator();

	return NULL;
}


//	#pragma mark -


/*!
	Determines if the data in inSource is of the STXT format.

	\param header the STXT stream header read in by Identify() or Translate()
	\param inSource the stream with the STXT data
	\param outInfo information about the type of data from inSource is stored here
	\param outType the desired output type for the data in inSource
	\param ptxtheader if this is not NULL, the TEXT header from
		inSource is copied to it
*/
status_t
identify_stxt_header(const TranslatorStyledTextStreamHeader &header,
	BPositionIO *inSource, translator_info *outInfo, uint32 outType,
	TranslatorStyledTextTextHeader *ptxtheader = NULL)
{
	const ssize_t ktxtsize = sizeof(TranslatorStyledTextTextHeader);
	const ssize_t kstylsize = sizeof(TranslatorStyledTextStyleHeader);

	uint8 buffer[max(ktxtsize, kstylsize)];

	// Check the TEXT header
	TranslatorStyledTextTextHeader txtheader;
	if (inSource->Read(buffer, ktxtsize) != ktxtsize)
		return B_NO_TRANSLATOR;

	memcpy(&txtheader, buffer, ktxtsize);
	if (swap_data(B_UINT32_TYPE, &txtheader, ktxtsize,
		B_SWAP_BENDIAN_TO_HOST) != B_OK)
		return B_ERROR;

	if (txtheader.header.magic != 'TEXT'
		|| txtheader.header.header_size != sizeof(TranslatorStyledTextTextHeader)
		|| txtheader.charset != B_UNICODE_UTF8)
		return B_NO_TRANSLATOR;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Review 2.11: a text size beyond what a text may hold (a negative
	// size read as unsigned among them) is not a styled text file; the
	// sum is taken in 64 bits.
	if (txtheader.header.data_size > BDocumentKit::kMaxStyledTextBytes)
		return B_NO_TRANSLATOR;
	// SPDX-SnippetEnd

	// skip the text data
	off_t seekresult, pos;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	pos = (off_t)header.header.header_size + txtheader.header.header_size
	// SPDX-SnippetEnd
		+ txtheader.header.data_size;
	seekresult = inSource->Seek(txtheader.header.data_size,
		SEEK_CUR);
	if (seekresult < pos)
		return B_NO_TRANSLATOR;
	if (seekresult > pos)
		return B_ERROR;

	// check the STYL header (not all STXT files have this)
	ssize_t read = 0;
	TranslatorStyledTextStyleHeader stylheader;
	read = inSource->Read(buffer, kstylsize);
	if (read < 0)
		return read;
	if (read != kstylsize && read != 0)
		return B_NO_TRANSLATOR;

	// If there is a STYL header
	if (read == kstylsize) {
		memcpy(&stylheader, buffer, kstylsize);
		if (swap_data(B_UINT32_TYPE, &stylheader, kstylsize,
			B_SWAP_BENDIAN_TO_HOST) != B_OK)
			return B_ERROR;

		if (stylheader.header.magic != 'STYL'
			|| stylheader.header.header_size !=
				sizeof(TranslatorStyledTextStyleHeader))
			return B_NO_TRANSLATOR;
	}

	// if output TEXT header is supplied, fill it with data
	if (ptxtheader) {
		ptxtheader->header.magic = txtheader.header.magic;
		ptxtheader->header.header_size = txtheader.header.header_size;
		ptxtheader->header.data_size = txtheader.header.data_size;
		ptxtheader->charset = txtheader.charset;
	}

	// return information about the data in the stream
	outInfo->type = B_STYLED_TEXT_FORMAT;
	outInfo->group = B_TRANSLATOR_TEXT;
	outInfo->quality = STXT_IN_QUALITY;
	outInfo->capability = STXT_IN_CAPABILITY;
	strlcpy(outInfo->name, B_TRANSLATE("Be styled text file"),
		sizeof(outInfo->name));
	strcpy(outInfo->MIME, "text/x-vnd.Be-stxt");

	return B_OK;
}


/*!
	Determines if the data in \a inSource is of the UTF8 plain

	\param data buffer containing data already read (must be at
		least DATA_BUFFER_SIZE bytes large)
	\param nread number of bytes that have already been read from the stream
	\param header the STXT stream header read in by Identify() or Translate()
	\param inSource the stream with the STXT data
	\param outInfo information about the type of data from inSource is stored here
	\param outType the desired output type for the data in inSource
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether \a data is UTF-8 without a NUL. When \a cut, the buffer ends
	where reading stopped, so a character cut off at the end is allowed.
*/
static bool
is_valid_utf8(const uint8* data, int32 length, bool cut)
{
	int32 i = 0;
	while (i < length) {
		uint8 byte = data[i];
		int32 follow;
		if (byte == 0)
			return false;
		else if (byte < 0x80)
			follow = 0;
		else if ((byte & 0xe0) == 0xc0 && byte >= 0xc2)
			follow = 1;
		else if ((byte & 0xf0) == 0xe0)
			follow = 2;
		else if ((byte & 0xf8) == 0xf0 && byte <= 0xf4)
			follow = 3;
		else
			return false;
		if (i + follow >= length)
			return cut;
		for (int32 j = 1; j <= follow; j++) {
			if ((data[i + j] & 0xc0) != 0x80)
				return false;
		}
		i += follow + 1;
	}
	return true;
}
// SPDX-SnippetEnd


status_t
identify_text(uint8* data, int32 bytesRead, BPositionIO* source,
	translator_info* outInfo, uint32 outType, BString& encoding)
{
	ssize_t readLater = source->Read(data + bytesRead, DATA_BUFFER_SIZE - bytesRead);
	if (readLater < B_OK)
		return B_NO_TRANSLATOR;

	bytesRead += readLater;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// An empty file is an empty text: ICU finds no character set in no
	// bytes, and StyledEdit then said "Unsupported format" for an empty
	// .txt (a new document saved empty by Writan, a file made with touch).
	if (bytesRead == 0)
		encoding = "UTF-8";
	else {
// SPDX-SnippetEnd
	BPrivate::BTextEncoding textEncoding((char*)data, (size_t)bytesRead);
	encoding = textEncoding.GetName();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "r5-stxt-debug identify bytes=%d icu=\"%s\"", (int)bytesRead,
		encoding.String());
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// ICU finds no character set in a few bytes ("sdfsfsdfa", a word saved
	// as plain text by Writan): valid UTF-8, ASCII included, is UTF-8.
	if (encoding.IsEmpty()
		&& is_valid_utf8(data, bytesRead, bytesRead == DATA_BUFFER_SIZE))
		encoding = "UTF-8";
// SPDX-SnippetEnd
	if (encoding.IsEmpty()) {
		/* No valid character encoding found! */
		return B_NO_TRANSLATOR;
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	}
// SPDX-SnippetEnd

	float capability = TEXT_IN_CAPABILITY;
	if (bytesRead < 20)
		capability = .1f;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "r5-stxt-debug identify ok encoding=\"%s\" weight=%g",
		encoding.String(), TEXT_IN_QUALITY * capability);
// SPDX-SnippetEnd

	// return information about the data in the stream
	outInfo->type = B_TRANSLATOR_TEXT;
	outInfo->group = B_TRANSLATOR_TEXT;
	outInfo->quality = TEXT_IN_QUALITY;
	outInfo->capability = capability;

	strlcpy(outInfo->name, B_TRANSLATE("Plain text file"),
		sizeof(outInfo->name));

	//strlcpy(outInfo->MIME, type.Type(), sizeof(outInfo->MIME));
	strcpy(outInfo->MIME, "text/plain");
	return B_OK;
}


// ---------------------------------------------------------------
// translate_from_stxt
//
// Translates the data in inSource to the type outType and stores
// the translated data in outDestination.
//
// Preconditions:
//
// Parameters:	inSource,	the data to be translated
//
//				outDestination,	where the translated data is
//								put
//
//				outType,	the type to convert inSource to
//
//				txtheader, 	the TEXT header from inSource
//
//
// Postconditions:
//
// Returns: B_BAD_VALUE, if outType is invalid
//
// B_NO_TRANSLATOR, if this translator doesn't understand the data
//
// B_ERROR, if there was an error allocating memory or converting
//          data
//
// B_OK, if all went well
// ---------------------------------------------------------------
status_t
translate_from_stxt(BPositionIO *inSource, BPositionIO *outDestination,
		uint32 outType, const TranslatorStyledTextTextHeader &txtheader)
{
	if (inSource->Seek(0, SEEK_SET) != 0)
		return B_ERROR;

	const ssize_t kstxtsize = sizeof(TranslatorStyledTextStreamHeader);
	const ssize_t ktxtsize = sizeof(TranslatorStyledTextTextHeader);

	bool btoplain;
	if (outType == B_TRANSLATOR_TEXT)
		btoplain = true;
	else if (outType == B_STYLED_TEXT_FORMAT)
		btoplain = false;
	else
		return B_BAD_VALUE;

	uint8 buffer[READ_BUFFER_SIZE];
	ssize_t nread = 0, nwritten = 0, nreed = 0, ntotalread = 0;

	// skip to the actual text data when outputting a
	// plain text file
	if (btoplain) {
		if (inSource->Seek(kstxtsize + ktxtsize, SEEK_CUR) !=
			kstxtsize + ktxtsize)
			return B_ERROR;
	}

	// Read data from inSource
	// When outputing B_TRANSLATOR_TEXT, the loop stops when all of
	// the text data has been read and written.
	// When outputting B_STYLED_TEXT_FORMAT, the loop stops when all
	// of the data from inSource has been read and written.
	if (btoplain)
		nreed = min((size_t)READ_BUFFER_SIZE,
			(size_t)txtheader.header.data_size - ntotalread);
	else
		nreed = READ_BUFFER_SIZE;
	nread = inSource->Read(buffer, nreed);
	while (nread > 0) {
		nwritten = outDestination->Write(buffer, nread);
		if (nwritten != nread)
			return B_ERROR;

		if (btoplain) {
			ntotalread += nread;
			nreed = min((size_t)READ_BUFFER_SIZE,
				(size_t)txtheader.header.data_size - ntotalread);
		} else
			nreed = READ_BUFFER_SIZE;
		nread = inSource->Read(buffer, nreed);
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A read that failed is not the end of the text.
	if (nread < 0)
		return nread;
	// SPDX-SnippetEnd

	if (btoplain && static_cast<ssize_t>(txtheader.header.data_size) !=
		ntotalread)
		// If not all of the text data was able to be read...
		return B_NO_TRANSLATOR;
	else
		return B_OK;
}

// ---------------------------------------------------------------
// output_headers
//
// Outputs the Stream and Text headers from the B_STYLED_TEXT_FORMAT
// to outDestination, setting the data_size member of the text header
// to text_data_size
//
// Preconditions:
//
// Parameters:	outDestination,	where the translated data is
//								put
//
//				text_data_size, number of bytes in data section
//							    of the TEXT header
//
//
// Postconditions:
//
// Returns:
//
// B_ERROR, if there was an error writing to outDestination or
// 	an error with converting the byte order
//
// B_OK, if all went well
// ---------------------------------------------------------------
status_t
output_headers(BPositionIO *outDestination, uint32 text_data_size)
{
	const int32 kHeadersSize = sizeof(TranslatorStyledTextStreamHeader) +
		sizeof(TranslatorStyledTextTextHeader);
	status_t result;
	TranslatorStyledTextStreamHeader stxtheader;
	TranslatorStyledTextTextHeader txtheader;

	uint8 buffer[kHeadersSize];

	stxtheader.header.magic = 'STXT';
	stxtheader.header.header_size = sizeof(TranslatorStyledTextStreamHeader);
	stxtheader.header.data_size = 0;
	stxtheader.version = 100;
	memcpy(buffer, &stxtheader, stxtheader.header.header_size);

	txtheader.header.magic = 'TEXT';
	txtheader.header.header_size = sizeof(TranslatorStyledTextTextHeader);
	txtheader.header.data_size = text_data_size;
	txtheader.charset = B_UNICODE_UTF8;
	memcpy(buffer + stxtheader.header.header_size, &txtheader,
		txtheader.header.header_size);

	// write out headers in Big Endian byte order
	result = swap_data(B_UINT32_TYPE, buffer, kHeadersSize,
		B_SWAP_HOST_TO_BENDIAN);
	if (result == B_OK) {
		ssize_t nwritten = 0;
		nwritten = outDestination->Write(buffer, kHeadersSize);
		if (nwritten != kHeadersSize)
			return B_ERROR;
		else
			return B_OK;
	}

	return result;
}

// ---------------------------------------------------------------
// output_styles
//
// Writes out the actual style information into outDestination
// using the data from pflatRunArray
//
// Preconditions:
//
// Parameters:	outDestination,	where the translated data is
//								put
//
//				text_size,		size in bytes of the text in
//								outDestination
//
//				data_size,		size of pflatRunArray
//
// Postconditions:
//
// Returns:
//
// B_ERROR, if there was an error writing to outDestination or
// 	an error with converting the byte order
//
// B_OK, if all went well
// ---------------------------------------------------------------
status_t
output_styles(BPositionIO *outDestination, uint32 text_size,
	uint8 *pflatRunArray, ssize_t data_size)
{
	const ssize_t kstylsize = sizeof(TranslatorStyledTextStyleHeader);

	uint8 buffer[kstylsize];

	// output STYL header
	TranslatorStyledTextStyleHeader stylheader;
	stylheader.header.magic = 'STYL';
	stylheader.header.header_size =
		sizeof(TranslatorStyledTextStyleHeader);
	stylheader.header.data_size = data_size;
	stylheader.apply_offset = 0;
	stylheader.apply_length = text_size;

	memcpy(buffer, &stylheader, kstylsize);
	if (swap_data(B_UINT32_TYPE, buffer, kstylsize,
		B_SWAP_HOST_TO_BENDIAN) != B_OK)
		return B_ERROR;
	if (outDestination->Write(buffer, kstylsize) != kstylsize)
		return B_ERROR;

	// output actual style information
	if (outDestination->Write(pflatRunArray,
		data_size) != data_size)
		return B_ERROR;

	return B_OK;
}


/*!
	Convert the plain text (UTF8) from inSource to plain or
	styled text in outDestination
*/
status_t
translate_from_text(BPositionIO* source, BString encoding, bool forceEncoding,
	BPositionIO* destination, uint32 outType)
{
	if (outType != B_TRANSLATOR_TEXT && outType != B_STYLED_TEXT_FORMAT)
		return B_BAD_VALUE;

	// find the length of the text
	off_t size = source->Seek(0, SEEK_END);
	if (size < 0)
		return (status_t)size;
	if (size > UINT32_MAX && outType == B_STYLED_TEXT_FORMAT)
		return B_NOT_SUPPORTED;

	status_t status = source->Seek(0, SEEK_SET);
	if (status < B_OK)
		return status;

	if (outType == B_STYLED_TEXT_FORMAT) {
		// output styled text headers
		status = output_headers(destination, (uint32)size);
		if (status != B_OK)
			return status;
	}

	class MallocBuffer {
		public:
			MallocBuffer() : fBuffer(NULL), fSize(0) {}
			~MallocBuffer() { free(fBuffer); }

			void* Buffer() { return fBuffer; }
			size_t Size() const { return fSize; }

			status_t
			Allocate(size_t size)
			{
				fBuffer = malloc(size);
				if (fBuffer != NULL) {
					fSize = size;
					return B_OK;
				}
				return B_NO_MEMORY;
			}

		private:
			void*	fBuffer;
			size_t	fSize;
	} encodingBuffer;

	BNode* node = dynamic_cast<BNode*>(source);
	if (node != NULL) {
		// determine encoding, if available
		bool hasAttribute = false;
		if (encoding.String() && !forceEncoding) {
			attr_info info;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Review 3.5: a file without the attribute leaves `info` unset.
			if (node->GetAttrInfo("be:encoding", &info) != B_OK)
				info.type = 0;
			// SPDX-SnippetEnd

			if ((info.type == B_STRING_TYPE) && (node->ReadAttrString(
					"be:encoding", &encoding) == B_OK)) {
				hasAttribute = true;
			} else if (info.type == B_INT32_TYPE) {
				// Try the BeOS version of the atribute, which used an int32
				// and a well-known list of encodings.
				int32 value;
				ssize_t bytesRead = node->ReadAttr("be:encoding", B_INT32_TYPE, 0,
					&value, sizeof(value));
				if (bytesRead == (ssize_t)sizeof(value)) {
					if (value != 65535) {
						const BCharacterSet* characterSet
							= BCharacterSetRoster::GetCharacterSetByConversionID(value);
						if (characterSet != NULL)
							encoding = characterSet->GetName();
					}
				}
			}
		} else {
			hasAttribute = true;
				// we don't write the encoding in this case
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Without the buffer the text would go out unconverted.
		if (!encoding.IsEmpty()
			&& encodingBuffer.Allocate(READ_BUFFER_SIZE * 4) != B_OK)
			return B_NO_MEMORY;
		// SPDX-SnippetEnd

		if (!hasAttribute && !encoding.IsEmpty()) {
			// add encoding attribute, so that someone opening the file can
			// retrieve it for persistance
			node->WriteAttrString("be:encoding", &encoding);
		}
	}

	off_t outputSize = 0;
	ssize_t bytesRead;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Review 1.23 (check of round 8): one ICU conversion for the whole text.
	// BTextEncoding::Decode() flushes on every call, so a character cut by
	// the end of a read failed, and the state of UTF-16 or ISO-2022-JP was
	// lost after each read. Here the converters and the pivot buffer live
	// for the whole text, and only the last call flushes.
	struct Converters {
		UConverter*	from;
		UConverter*	to;
		Converters() : from(NULL), to(NULL) {}
		~Converters()
		{
			if (from != NULL)
				ucnv_close(from);
			if (to != NULL)
				ucnv_close(to);
		}
	} converters;
	UChar pivot[1024];
	UChar* pivotSource = pivot;
	UChar* pivotTarget = pivot;
	bool firstConversion = true;
	if (encodingBuffer.Size() != 0) {
		UErrorCode error = U_ZERO_ERROR;
		converters.from = ucnv_open(encoding.String(), &error);
		if (U_SUCCESS(error))
			converters.to = ucnv_open("UTF-8", &error);
		if (U_FAILURE(error) || converters.from == NULL
			|| converters.to == NULL)
			return B_ERROR;
	}
	// Converts `length` bytes; `last` flushes what the converter still
	// holds.
	auto convert = [&](const char* input, size_t length, bool last)
		-> status_t {
		const char* next = input;
		const char* limit = input + length;
		UErrorCode error;
		do {
			error = U_ZERO_ERROR;
			char* start = (char*)encodingBuffer.Buffer();
			char* target = start;
			ucnv_convertEx(converters.to, converters.from, &target,
				start + encodingBuffer.Size(), &next, limit, pivot,
				&pivotSource, &pivotTarget, pivot + B_COUNT_OF(pivot),
				firstConversion, last, &error);
			firstConversion = false;
			ssize_t produced = target - start;
			if (produced > 0) {
				ssize_t bytesWritten = destination->Write(start, produced);
				if (bytesWritten != produced)
					return bytesWritten < B_OK ? bytesWritten : B_ERROR;
				outputSize += produced;
			}
		} while (error == U_BUFFER_OVERFLOW_ERROR);
		return U_SUCCESS(error) ? B_OK : B_ERROR;
	};
// SPDX-SnippetEnd

	// output the actual text part of the data
	do {
		uint8 buffer[READ_BUFFER_SIZE];
		bytesRead = source->Read(buffer, READ_BUFFER_SIZE);
		if (bytesRead < B_OK)
			return bytesRead;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (bytesRead == 0) {
			// Review 1.23: the end of the text flushes the converter.
			if (encodingBuffer.Size() != 0) {
				// ICU refuses a NULL source (ucnv_convertEx() sets
				// U_ILLEGAL_ARGUMENT_ERROR for *source == NULL), which
				// failed every text here; an empty range flushes.
				status = convert((const char*)buffer, 0, true);
				if (status != B_OK)
					return status;
			}
			break;
		}
		// SPDX-SnippetEnd

		if (encodingBuffer.Size() == 0) {
			// default, no encoding
			ssize_t bytesWritten = destination->Write(buffer, bytesRead);
			if (bytesWritten != bytesRead) {
				if (bytesWritten < B_OK)
					return bytesWritten;

				return B_ERROR;
			}

			outputSize += bytesRead;
		} else {
			// decode text file to UTF-8
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Review 1.23: no flush here; a cut character waits for the
			// next read.
			status = convert((const char*)buffer, bytesRead, false);
			if (status != B_OK)
				return status;
// SPDX-SnippetEnd
		}
	} while (bytesRead > 0);

	if (outType != B_STYLED_TEXT_FORMAT)
		return B_OK;

	if (encodingBuffer.Size() != 0 && size != outputSize) {
		if (outputSize > UINT32_MAX)
			return B_NOT_SUPPORTED;

		// we need to update the header as the decoded text size has changed
		status = destination->Seek(0, SEEK_SET);
		if (status == B_OK)
			status = output_headers(destination, (uint32)outputSize);
		if (status == B_OK)
			status = destination->Seek(0, SEEK_END);

		if (status < B_OK)
			return status;
	}

	// Read file attributes if outputting styled data
	// and source is a BNode object

	if (node == NULL)
		return B_OK;

	// Try to read styles - we only propagate an error if the actual on-disk
	// data is likely to be okay

	const char *kAttrName = "styles";
	attr_info info;
	if (node->GetAttrInfo(kAttrName, &info) != B_OK)
		return B_OK;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (info.type != B_RAW_TYPE || info.size < 160
		// Review 2.11: no style attribute larger than a text may be.
		|| info.size > (off_t)BDocumentKit::kMaxStyledTextBytes
		) {
		// SPDX-SnippetEnd
		// styles seem to be broken, but since we got the text,
		// we don't propagate the error
		return B_OK;
	}

	uint8* flatRunArray = new (std::nothrow) uint8[info.size];
	if (flatRunArray == NULL)
		return B_NO_MEMORY;

	bytesRead = node->ReadAttr(kAttrName, B_RAW_TYPE, 0, flatRunArray, info.size);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (bytesRead != info.size) {
		delete[] flatRunArray;
		return B_OK;
	}

	// The styles cover the text as written, which may have been
	// converted to UTF-8; a failed write is reported.
	if (outputSize > UINT32_MAX) {
		delete[] flatRunArray;
		return B_NOT_SUPPORTED;
	}
	status = output_styles(destination, (uint32)outputSize, flatRunArray,
		info.size);

	delete[] flatRunArray;
	return status;
	// SPDX-SnippetEnd
}


//	#pragma mark -


STXTTranslator::STXTTranslator()
	: BaseTranslator(B_TRANSLATE("StyledEdit files"),
		B_TRANSLATE("StyledEdit file translator"),
		STXT_TRANSLATOR_VERSION,
		sInputFormats, kNumInputFormats,
		sOutputFormats, kNumOutputFormats,
		"STXTTranslator_Settings",
		sDefaultSettings, kNumDefaultSettings,
		B_TRANSLATOR_TEXT, B_STYLED_TEXT_FORMAT)
{
}


STXTTranslator::~STXTTranslator()
{
}


status_t
STXTTranslator::Identify(BPositionIO *inSource,
	const translation_format *inFormat, BMessage *ioExtension,
	translator_info *outInfo, uint32 outType)
{
	if (!outType)
		outType = B_TRANSLATOR_TEXT;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Review 3.9
	if (inSource == NULL || outInfo == NULL)
		return B_BAD_VALUE;
	if (is_document_stream(*inSource)) {
		// The base format, to plain or styled text
		if (outType != B_TRANSLATOR_TEXT && outType != B_STYLED_TEXT_FORMAT)
			return B_NO_TRANSLATOR;
		outInfo->type = BDocumentKit::R5_DOCUMENT_FORMAT;
		outInfo->group = B_TRANSLATOR_TEXT;
		outInfo->quality = R5DC_IN_QUALITY;
		outInfo->capability = R5DC_IN_CAPABILITY;
		strlcpy(outInfo->name, B_TRANSLATE("R5 document"),
			sizeof(outInfo->name));
		strlcpy(outInfo->MIME, R5_DOCUMENT_MIME_TYPE, sizeof(outInfo->MIME));
		return B_OK;
	}
	if (outType == BDocumentKit::R5_DOCUMENT_FORMAT)
		outType = B_STYLED_TEXT_FORMAT;
			// plain and styled text become a document through styled text
// SPDX-SnippetEnd

	if (outType != B_TRANSLATOR_TEXT && outType != B_STYLED_TEXT_FORMAT)
		return B_NO_TRANSLATOR;

	const ssize_t kstxtsize = sizeof(TranslatorStyledTextStreamHeader);

	uint8 buffer[DATA_BUFFER_SIZE];
	status_t nread = 0;
	// Read in the header to determine
	// if the data is supported
	nread = inSource->Read(buffer, kstxtsize);
	if (nread < 0)
		return nread;

	// read in enough data to fill the stream header
	if (nread == kstxtsize) {
		TranslatorStyledTextStreamHeader header;
		memcpy(&header, buffer, kstxtsize);
		if (swap_data(B_UINT32_TYPE, &header, kstxtsize,
				B_SWAP_BENDIAN_TO_HOST) != B_OK)
			return B_ERROR;

		if (header.header.magic == B_STYLED_TEXT_FORMAT
			&& header.header.header_size == (int32)kstxtsize
			&& header.header.data_size == 0
			&& header.version == 100)
			return identify_stxt_header(header, inSource, outInfo, outType);
	}

	// if the data is not styled text, check if it is plain text
	BString encoding;
	return identify_text(buffer, nread, inSource, outInfo, outType, encoding);
}


status_t
STXTTranslator::Translate(BPositionIO* source, const translator_info* info,
	BMessage* ioExtension, uint32 outType, BPositionIO* outDestination)
{
	if (!outType)
		outType = B_TRANSLATOR_TEXT;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Review 3.9
	if (source == NULL || outDestination == NULL)
		return B_BAD_VALUE;
	bool fromDocument = is_document_stream(*source);
	if (fromDocument || outType == BDocumentKit::R5_DOCUMENT_FORMAT) {
		if (outDestination == NULL)
			return B_BAD_VALUE;
		// Check of round 8, 3.4 and N26: the document calls used here
		// read and write the runs flattened, without BFont, so no
		// app_server and no BApplication is needed.

		BDocumentKit::page_setup setup;
		BDocumentKit::default_page_setup(&setup, false);
		BDocumentKit::character_attributes text;
		BDocumentKit::default_character_attributes(&text);
		BDocumentKit::BDocument document(setup, text);
		status_t status = document.InitCheck();
		if (status != B_OK)
			return status;

		if (fromDocument) {
			if (outType != B_TRANSLATOR_TEXT && outType != B_STYLED_TEXT_FORMAT)
				return B_NO_TRANSLATOR;
			status = document.Unflatten(source);
			if (status != B_OK)
				return status;
			return write_document(document, outType, *outDestination);
		}

		// Plain or styled text: the usual way to styled text (with the
		// character set found or asked for), then into a document.
		BMallocIO styled;
		status = Translate(source, info, ioExtension, B_STYLED_TEXT_FORMAT,
			&styled);
		if (status != B_OK)
			return status;
		styled.Seek(0, SEEK_SET);
		status = read_styled_text(styled, document);
		if (status != B_OK)
			return status;
		return document.Flatten(outDestination);
	}
// SPDX-SnippetEnd

	if (outType != B_TRANSLATOR_TEXT && outType != B_STYLED_TEXT_FORMAT)
		return B_NO_TRANSLATOR;

	const ssize_t headerSize = sizeof(TranslatorStyledTextStreamHeader);
	uint8 buffer[DATA_BUFFER_SIZE];
	status_t result;
	translator_info outInfo;
	// Read in the header to determine
	// if the data is supported
	ssize_t bytesRead = source->Read(buffer, headerSize);
	if (bytesRead < 0)
		return bytesRead;

	// read in enough data to fill the stream header
	if (bytesRead == headerSize) {
		TranslatorStyledTextStreamHeader header;
		memcpy(&header, buffer, headerSize);
		if (swap_data(B_UINT32_TYPE, &header, headerSize,
				B_SWAP_BENDIAN_TO_HOST) != B_OK)
			return B_ERROR;

		if (header.header.magic == B_STYLED_TEXT_FORMAT
			&& header.header.header_size == sizeof(TranslatorStyledTextStreamHeader)
			&& header.header.data_size == 0
			&& header.version == 100) {
			TranslatorStyledTextTextHeader textHeader;
			result = identify_stxt_header(header, source, &outInfo, outType,
				&textHeader);
			if (result != B_OK)
				return result;

			return translate_from_stxt(source, outDestination, outType, textHeader);
		}
	}

	// if the data is not styled text, check if it is ASCII text
	bool forceEncoding = false;
	BString encoding;
	result = identify_text(buffer, bytesRead, source, &outInfo, outType, encoding);
	if (result != B_OK)
		return result;

	if (ioExtension != NULL) {
		const char* value;
		if (ioExtension->FindString("be:encoding", &value) == B_OK
			&& value[0]) {
			// override encoding
			encoding = value;
			forceEncoding = true;
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t r5Result = translate_from_text(source, encoding, forceEncoding,
		outDestination, outType);
	syslog(LOG_INFO, "r5-stxt-debug translate encoding=\"%s\" force=%d outType=0x%lx "
		"result=0x%lx", encoding.String(), forceEncoding ? 1 : 0,
		(unsigned long)outType, (unsigned long)r5Result);
	return r5Result;
// SPDX-SnippetEnd
}


BView *
STXTTranslator::NewConfigView(TranslatorSettings *settings)
{
	return new STXTView(BRect(0, 0, 225, 175),
		B_TRANSLATE("STXTTranslator Settings"),
		B_FOLLOW_ALL, B_WILL_DRAW, settings);
}

