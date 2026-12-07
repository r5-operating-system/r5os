/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_LIST_NUMBERING_H
#define _R5_LIST_NUMBERING_H


#include <SupportDefs.h>

#include <document/DocumentDefs.h>


class BString;


namespace BDocumentKit {


class BDocument;


// The labels of list items ("1.", "a)", "•") for many paragraphs in a row,
// the same as BDocument::GetListLabel() gives. GetListLabel() counts the
// items from the top of the flow each time; this object counts each flow
// once while the paragraphs come in order, so a layout of a long list is
// not quadratic. Make one for a pass over a document that does not change
// during it; Reset() after a change.
class BListNumbering {
public:
								BListNumbering(const BDocument* document);
								~BListNumbering();

			status_t			InitCheck() const;

			status_t			GetLabel(const document_location& position,
									BString* label);
			void				Reset();

private:
								BListNumbering(const BListNumbering&);
			BListNumbering&		operator=(const BListNumbering&);

			struct Data;

			Data*				fData;
			// Review 6.2: room to grow, as in the other classes.
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_LIST_NUMBERING_H
