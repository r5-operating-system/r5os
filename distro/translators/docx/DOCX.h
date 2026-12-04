/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Word documents (DOCX), written for R5 from ECMA-376 Part 1
 * (WordprocessingML, transitional, as Word saves it) and Part 2 (Open
 * Packaging Conventions). No code from another DOCX program.
 */
#ifndef DOCX_H
#define DOCX_H


#include <DataIO.h>
#include <Message.h>

#include <document/Document.h>


#define DOCX_FORMAT			'DOCX'
#define DOCX_MIME_TYPE		"application/vnd.openxmlformats-officedocument." \
	"wordprocessingml.document"


// Whether `source` is a Word document: a ZIP package whose
// [Content_Types].xml names a WordprocessingML main part. Reads only the
// ZIP directory and that one entry.
bool is_docx(BPositionIO& source);

// What a document has that Writan cannot keep: one string per kind, added to
// the translator's extension message ("tracked changes", "comments",
// "fields", "equations", "SmartArt", "shapes", "drawings", "charts",
// "objects", "page headers").
#define DOCX_LOST_FIELD		"r5:lost"

// The DOCX package in `data` into `document`; what is lost is added to
// `lost` when it is not NULL.
status_t docx_to_document(const void* data, size_t size,
	BDocumentKit::BDocument& document, BMessage* lost = NULL);

// `document` as a DOCX package. `pages`, when not NULL, holds the page
// numbers a program laid out (R5_DOCUMENT_PAGES_* in
// <document/DocumentDefs.h>): the table of contents and the page
// cross-references are written with them.
status_t document_to_docx(const BDocumentKit::BDocument& document,
	BPositionIO& target, const BMessage* pages = NULL);


#endif	// DOCX_H
