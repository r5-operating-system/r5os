/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DOCUMENT_RTF_H
#define DOCUMENT_RTF_H


#include <document/Document.h>

#include "RTF.h"


// RTF into a Document Kit document: text (\u, \' and UTF-8), the font and
// colour tables, bold, italic, underline, strikeout, size, colour,
// highlight, alignment, indents, spacing, the paper and margins, and the
// title and author of \info.
status_t rtf_to_document(RTF::Header& header,
	BDocumentKit::BDocument& document);

// A Document Kit document as RTF 1.9 with \ansicpg1252 and \u for all
// text that is not ASCII.
status_t document_to_rtf(const BDocumentKit::BDocument& document,
	BPositionIO& target);


#endif	// DOCUMENT_RTF_H
