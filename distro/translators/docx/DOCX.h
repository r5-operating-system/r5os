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

#include <document/Document.h>


#define DOCX_FORMAT			'DOCX'
#define DOCX_MIME_TYPE		"application/vnd.openxmlformats-officedocument." \
	"wordprocessingml.document"


// Whether `source` is a Word document: a ZIP package whose
// [Content_Types].xml names a WordprocessingML main part. Reads only the
// ZIP directory and that one entry.
bool is_docx(BPositionIO& source);

// The DOCX package in `data` into `document`.
status_t docx_to_document(const void* data, size_t size,
	BDocumentKit::BDocument& document);

// `document` as a DOCX package.
status_t document_to_docx(const BDocumentKit::BDocument& document,
	BPositionIO& target);


#endif	// DOCX_H
