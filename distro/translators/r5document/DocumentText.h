/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DOCUMENT_TEXT_H
#define DOCUMENT_TEXT_H


#include <DataIO.h>

#include <document/Document.h>


// Shared by R5's text translators (plain text, RTF, ODT): between a Document
// Kit document and plain text, Be styled text (STXT) and the base format.

// Whether `stream` holds the base format; it is left at its start.
bool is_document_stream(BPositionIO& stream);

// Copies the rest of `source` to `target`.
status_t copy_stream(BPositionIO& source, BPositionIO& target);

// UTF-8 text; each line becomes a paragraph with no space around it.
status_t read_plain_text(BPositionIO& source,
	BDocumentKit::BDocument& document);

// A B_STYLED_TEXT_FORMAT stream.
status_t read_styled_text(BPositionIO& source,
	BDocumentKit::BDocument& document);

// B_TRANSLATOR_TEXT (UTF-8, and the "styles" attribute when the target is a
// file, as StyledEdit reads it), B_STYLED_TEXT_FORMAT or
// R5_DOCUMENT_FORMAT.
status_t write_document(const BDocumentKit::BDocument& document,
	uint32 type, BPositionIO& target);


#endif	// DOCUMENT_TEXT_H
