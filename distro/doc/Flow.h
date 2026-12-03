/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_FLOW_H
#define _R5_FLOW_H


#include <SupportDefs.h>


class BMessage;


namespace BDocumentKit {


class BBlock;


// Blocks in order: the body of a section, its header or its footer. A flow
// owns its blocks.
class BFlow {
public:
								BFlow();
								BFlow(const BFlow& other);
								~BFlow();

			BFlow&				operator=(const BFlow& other);

			int32				CountBlocks() const;
			BBlock*				BlockAt(int32 index) const;
			status_t			AddBlock(BBlock* block, int32 index = -1);
			BBlock*				RemoveBlock(int32 index);
			void				MakeEmpty();

			// No text in any paragraph, and no other block.
			bool				IsEmpty() const;

			status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

private:
			struct Data;

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_FLOW_H
