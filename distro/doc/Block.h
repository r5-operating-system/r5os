/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_BLOCK_H
#define _R5_BLOCK_H


#include <SupportDefs.h>


class BMessage;


namespace BDocumentKit {


class BFlow;


enum block_kind {
	B_PARAGRAPH_BLOCK	= 1,
	B_TABLE_BLOCK		= 2,	// BTable, format version 2
	B_IMAGE_BLOCK		= 3,	// BImageBlock, format version 2
	B_CONTENTS_BLOCK	= 4,	// BContentsBlock, format version 3
	B_SHAPE_BLOCK		= 5,	// BShapeBlock, format version 3 (round 3b)
	B_CHART_BLOCK		= 6,	// BChartBlock, format version 3 (round 3b)
	// A block of a kind this library does not know is kept as it was read
	// and written back unchanged.
	B_UNKNOWN_BLOCK		= 0
};


// One block of a flow: a paragraph, a table or an image.
class BBlock {
public:
	virtual						~BBlock();

			block_kind			Kind() const;

	virtual	BBlock*				Clone() const = 0;
	// In the base format: a "block" message with "r5:kind" (int32).
	virtual	status_t			Archive(BMessage* archive) const = 0;
	// A new block from an archive; a kind it does not know is kept as it
	// is. NULL when the archive is not a block.
	static	BBlock*				Instantiate(const BMessage* archive);

protected:
								BBlock(block_kind kind);

private:
	virtual	void				_ReservedBlock1();
	virtual	void				_ReservedBlock2();
	virtual	void				_ReservedBlock3();
	virtual	void				_ReservedBlock4();

			block_kind			fKind;
			uint32				_reserved[4];
};


// The flows inside a block (round 3b): the cells of a table, the text of
// a text box; 0 and NULL for the other blocks. A location in such a flow
// has `cell` = index + 1.
int32	count_block_flows(const BBlock* block);
BFlow*	block_flow_at(const BBlock* block, int32 index);


}	// namespace BDocumentKit


#endif	// _R5_BLOCK_H
