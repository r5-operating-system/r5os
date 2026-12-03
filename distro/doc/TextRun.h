/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_TEXT_RUN_H
#define _R5_TEXT_RUN_H


#include <String.h>

#include <document/DocumentDefs.h>


namespace BDocumentKit {


// A piece of a paragraph's text with one look: UTF-8 text and its
// character attributes. A paragraph owns its runs.
class BTextRun {
public:
								BTextRun(const char* text,
									const character_attributes& attributes);
								BTextRun(const BTextRun& other);
								~BTextRun();

			BTextRun&			operator=(const BTextRun& other);

			const char*			Text() const;
			int32				Length() const;
			const character_attributes& Attributes() const;

			void				SetText(const char* text, int32 length = -1);
			void				SetAttributes(
									const character_attributes& attributes);

private:
			friend class BParagraph;

			BString				fText;
			character_attributes fAttributes;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_TEXT_RUN_H
