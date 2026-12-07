/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_SECTION_H
#define _R5_SECTION_H


#include <SupportDefs.h>

#include <document/DocumentDefs.h>


class BMessage;


namespace BDocumentKit {


class BBlock;
class BFlow;


// A part of a document with one page setup, and its blocks in order (the
// body), with a header and a footer for its pages. A section owns its
// blocks. The block calls are those of the body.
class BSection {
public:
								BSection(const page_setup& setup);
								BSection(const BSection& other);
								~BSection();

			const page_setup&	PageSetup() const;
			void				SetPageSetup(const page_setup& setup);

			int32				CountBlocks() const;
			BBlock*				BlockAt(int32 index) const;
			// Takes the block; index -1 appends.
			status_t			AddBlock(BBlock* block, int32 index = -1);
			// Gives the block to the caller.
			BBlock*				RemoveBlock(int32 index);

			status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

			// Format version 2: B_BODY_FLOW, B_HEADER_FLOW or
			// B_FOOTER_FLOW. A header or footer that IsEmpty() is not shown.
			BFlow*				Flow(int32 flow) const;

			// B_NO_MEMORY when the section has no room for its blocks.
			status_t			InitCheck() const;

private:
			struct Data;

			BSection&			operator=(const BSection&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_SECTION_H
