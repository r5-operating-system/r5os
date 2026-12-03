/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_STYLE_H
#define _R5_STYLE_H


#include <SupportDefs.h>

#include <document/DocumentDefs.h>


class BMessage;


namespace BDocumentKit {


// A named paragraph or character style. A style sets only the fields its
// masks name; the rest come from the style it is based on, and in the end
// from the document's default text and default_paragraph_attributes().
// A document keeps its styles by ID (BDocument::AddStyle()).
class BStyle {
public:
								BStyle(style_kind kind, const char* name);
								BStyle(const BStyle& other);
								~BStyle();

			BStyle&				operator=(const BStyle& other);

			int32				ID() const;
			style_kind			Kind() const;

			const char*			Name() const;
			void				SetName(const char* name);

			// The style this one builds on, and for a paragraph style the
			// style of the paragraph that Enter starts; 0 for none.
			int32				BasedOn() const;
			void				SetBasedOn(int32 id);
			int32				Next() const;
			void				SetNext(int32 id);

			const character_attributes& CharacterAttributes() const;
			uint32				CharacterMask() const;
			void				SetCharacterAttributes(
									const character_attributes& attributes,
									uint32 mask);

			// Only for a paragraph style.
			const paragraph_attributes& ParagraphAttributes() const;
			uint32				ParagraphMask() const;
			void				SetParagraphAttributes(
									const paragraph_attributes& attributes,
									uint32 mask);

			status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

private:
	friend class BDocument;

			struct Data;

			void				_SetID(int32 id);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_STYLE_H
