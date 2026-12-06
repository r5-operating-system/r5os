/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DocumentText.h"

#include <ByteOrder.h>
#include <File.h>
#include <String.h>
#include <TextView.h>
#include <TranslatorFormats.h>
#include <TypeConstants.h>

#include <document/DocumentLimits.h>
#include <document/Paragraph.h>
#include <document/Section.h>

#include <new>
#include <stdlib.h>
#include <string.h>


using namespace BDocumentKit;


static status_t
write_all(BPositionIO& target, const void* data, size_t size)
{
	ssize_t written = target.Write(data, size);
	if (written < 0)
		return written;
	return static_cast<size_t>(written) == size ? B_OK : B_IO_ERROR;
}


// The rest of `source`, at most kMaxStyledTextBytes: a larger text is
// refused, not cut, and an int32 length cannot overflow.
static status_t
read_rest(BPositionIO& source, BString* text)
{
	char buffer[4096];
	while (true) {
		ssize_t read = source.Read(buffer, sizeof(buffer));
		if (read < 0)
			return read;
		if (read == 0)
			return B_OK;
		if (static_cast<uint64>(text->Length()) + read > kMaxStyledTextBytes)
			return B_FILE_TOO_LARGE;
		text->Append(buffer, read);
	}
}


// Skips what a newer header has after the part this code knows, as
// Haiku's STXT translator does.
static bool
skip_header_rest(BPositionIO& source, int32 headerSize, size_t known)
{
	if (headerSize < 0 || static_cast<size_t>(headerSize) < known
		|| headerSize > 4096)
		return false;
	if (static_cast<size_t>(headerSize) > known)
		source.Seek(headerSize - known, SEEK_CUR);
	return true;
}


bool
is_document_stream(BPositionIO& stream)
{
	r5_document_header header;
	stream.Seek(0, SEEK_SET);
	ssize_t read = stream.Read(&header, sizeof(header));
	stream.Seek(0, SEEK_SET);
	return read == static_cast<ssize_t>(sizeof(header))
		&& B_BENDIAN_TO_HOST_INT32(header.magic) == R5_DOCUMENT_FORMAT;
}


status_t
copy_stream(BPositionIO& source, BPositionIO& target)
{
	char buffer[4096];
	while (true) {
		ssize_t read = source.Read(buffer, sizeof(buffer));
		if (read < 0)
			return read;
		if (read == 0)
			return B_OK;
		status_t status = write_all(target, buffer, read);
		if (status != B_OK)
			return status;
	}
}


static void
plain_paragraphs(BDocument& document)
{
	// Text from a plain or styled text file has its spacing in the lines
	// themselves, not around paragraphs.
	paragraph_attributes attributes = paragraph_attributes();
	attributes.alignment = B_PARAGRAPH_ALIGN_LEFT;
	attributes.line_spacing = 1.0f;
	for (int32 s = 0; s < document.CountSections(); s++) {
		BSection* section = document.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			if (BParagraph* paragraph = document.ParagraphAt(s, b))
				paragraph->SetAttributes(attributes);
		}
	}
}


status_t
read_plain_text(BPositionIO& source, BDocument& document)
{
	BString text;
	status_t status = read_rest(source, &text);
	if (status != B_OK)
		return status;
	// Windows line ends
	text.ReplaceAll("\r\n", "\n");
	status = document.SetToStyledText(text.String(), text.Length(), NULL);
	if (status == B_OK)
		plain_paragraphs(document);
	return status;
}


status_t
read_styled_text(BPositionIO& source, BDocument& document)
{
	TranslatorStyledTextStreamHeader streamHeader;
	TranslatorStyledTextTextHeader textHeader;
	if (source.Read(&streamHeader, sizeof(streamHeader))
			!= static_cast<ssize_t>(sizeof(streamHeader)))
		return B_NO_TRANSLATOR;
	swap_data(B_UINT32_TYPE, &streamHeader, sizeof(streamHeader),
		B_SWAP_BENDIAN_TO_HOST);
	if (!skip_header_rest(source, streamHeader.header.header_size,
			sizeof(streamHeader))
		|| source.Read(&textHeader, sizeof(textHeader))
			!= static_cast<ssize_t>(sizeof(textHeader)))
		return B_NO_TRANSLATOR;
	swap_data(B_UINT32_TYPE, &textHeader, sizeof(textHeader),
		B_SWAP_BENDIAN_TO_HOST);
	if (!skip_header_rest(source, textHeader.header.header_size,
			sizeof(textHeader)))
		return B_NO_TRANSLATOR;
	if (streamHeader.header.magic != B_STYLED_TEXT_FORMAT
		|| textHeader.header.magic != 'TEXT'
		|| textHeader.header.data_size < 0)
		return B_NO_TRANSLATOR;

	int32 length = textHeader.header.data_size;
	if (length < 0 || static_cast<uint32>(length) > kMaxStyledTextBytes)
		return B_NO_TRANSLATOR;
	char* text = static_cast<char*>(malloc(static_cast<size_t>(length) + 1));
	if (text == NULL)
		return B_NO_MEMORY;
	if (source.Read(text, length) != length) {
		free(text);
		return B_NO_TRANSLATOR;
	}
	text[length] = '\0';

	text_run_array* runs = NULL;
	TranslatorStyledTextStyleHeader styleHeader;
	if (source.Read(&styleHeader, sizeof(styleHeader))
			== static_cast<ssize_t>(sizeof(styleHeader))) {
		swap_data(B_UINT32_TYPE, &styleHeader, sizeof(styleHeader),
			B_SWAP_BENDIAN_TO_HOST);
		if (styleHeader.header.magic == 'STYL'
			&& skip_header_rest(source, styleHeader.header.header_size,
				sizeof(styleHeader))
			&& styleHeader.header.data_size > 0
			&& styleHeader.header.data_size < 16 * 1024 * 1024) {
			void* flat = malloc(styleHeader.header.data_size);
			if (flat != NULL && source.Read(flat,
					styleHeader.header.data_size)
					== styleHeader.header.data_size)
				runs = unflatten_run_array(flat,
					styleHeader.header.data_size);
			free(flat);
		}
	}

	status_t status = document.SetToStyledText(text, length, runs);
	if (status == B_OK)
		plain_paragraphs(document);
	BTextView::FreeRunArray(runs);
	free(text);
	return status;
}


static void
plain_line_breaks(BString& text)
{
	// U+2028, a line break inside a paragraph
	text.ReplaceAll("\xe2\x80\xa8", "\n");
}


status_t
write_document(const BDocument& document, uint32 type, BPositionIO& target)
{
	if (type == R5_DOCUMENT_FORMAT)
		return document.Flatten(&target);

	BString text;
	text_run_array* runs = NULL;
	status_t status = document.GetStyledText(&text, &runs);
	if (status != B_OK)
		return status;
	// One byte in place of three: the runs after each line break move.
	// Review 5.11: they move before the text changes, so the text is not
	// made twice, and not at all without a line break.
	if (runs != NULL && text.FindFirst("\xe2\x80\xa8") >= 0) {
		int32 removed = 0;
		int32 run = 0;
		for (int32 i = 0; i < text.Length(); i++) {
			while (run < runs->count && runs->runs[run].offset <= i) {
				runs->runs[run].offset -= removed;
				run++;
			}
			if (strncmp(text.String() + i, "\xe2\x80\xa8", 3) == 0) {
				removed += 2;
				i += 2;
			}
		}
		for (; run < runs->count; run++)
			runs->runs[run].offset -= removed;
	}
	plain_line_breaks(text);

	int32 flatSize = 0;
	void* flat = runs != NULL ? BTextView::FlattenRunArray(runs, &flatSize)
		: NULL;
	BTextView::FreeRunArray(runs);

	if (type == B_TRANSLATOR_TEXT) {
		status = write_all(target, text.String(), text.Length());
		BFile* file = dynamic_cast<BFile*>(&target);
		if (status == B_OK && file != NULL && flat != NULL) {
			ssize_t written = file->WriteAttr("styles", B_RAW_TYPE, 0, flat,
				flatSize);
			if (written != flatSize)
				file->RemoveAttr("styles");
		}
		free(flat);
		return status;
	}
	if (type != B_STYLED_TEXT_FORMAT) {
		free(flat);
		return B_NO_TRANSLATOR;
	}

	TranslatorStyledTextStreamHeader streamHeader;
	streamHeader.header.magic = B_STYLED_TEXT_FORMAT;
	streamHeader.header.header_size = sizeof(streamHeader);
	streamHeader.header.data_size = 0;
	streamHeader.version = 100;
	TranslatorStyledTextTextHeader textHeader;
	textHeader.header.magic = 'TEXT';
	textHeader.header.header_size = sizeof(textHeader);
	textHeader.header.data_size = text.Length();
	textHeader.charset = B_UNICODE_UTF8;
	TranslatorStyledTextStyleHeader styleHeader;
	styleHeader.header.magic = 'STYL';
	styleHeader.header.header_size = sizeof(styleHeader);
	styleHeader.header.data_size = flatSize;
	styleHeader.apply_offset = 0;
	styleHeader.apply_length = text.Length();
	swap_data(B_UINT32_TYPE, &streamHeader, sizeof(streamHeader),
		B_SWAP_HOST_TO_BENDIAN);
	swap_data(B_UINT32_TYPE, &textHeader, sizeof(textHeader),
		B_SWAP_HOST_TO_BENDIAN);
	swap_data(B_UINT32_TYPE, &styleHeader, sizeof(styleHeader),
		B_SWAP_HOST_TO_BENDIAN);

	status = write_all(target, &streamHeader, sizeof(streamHeader));
	if (status == B_OK)
		status = write_all(target, &textHeader, sizeof(textHeader));
	if (status == B_OK)
		status = write_all(target, text.String(), text.Length());
	if (status == B_OK && flat != NULL) {
		status = write_all(target, &styleHeader, sizeof(styleHeader));
		if (status == B_OK)
			status = write_all(target, flat, flatSize);
	}
	free(flat);
	return status;
}
