/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * OpenDocument text, written for R5 from the OASIS Open Document Format
 * 1.3 specification (Part 3: Schema). The ZIP local headers follow
 * WordCraft crates/validate/tests/common/raw_zip.rs (version 20, sizes in
 * the header). That part is marked in ODTWriter.cpp.
 */
#ifndef ODT_H
#define ODT_H


#include <DataIO.h>
#include <Message.h>

#include <document/Document.h>


#define ODT_FORMAT			'ODT '
#define ODT_MIME_TYPE		"application/vnd.oasis.opendocument.text"


// Whether the first bytes are an ODF package of a text document: a ZIP
// whose first entry is "mimetype" with ODT_MIME_TYPE, stored.
bool is_odt(const void* data, size_t size);

// The ODT package in `data` into `document`.
status_t odt_to_document(const void* data, size_t size,
	BDocumentKit::BDocument& document);

// The same, and what was left out ("table rows", "pictures", "parts")
// added to `lost` when it is not NULL. The three-argument call is unchanged.
status_t odt_to_document(const void* data, size_t size,
	BDocumentKit::BDocument& document, BMessage* lost);

// `document` as an ODT package.
// `pages`, when not NULL, holds the page numbers a program laid out
// (R5_DOCUMENT_PAGES_* in <document/DocumentDefs.h>): the table of contents
// and the page cross-references are written with them.
status_t document_to_odt(const BDocumentKit::BDocument& document,
	BPositionIO& target, const BMessage* pages = NULL);


#endif	// ODT_H
