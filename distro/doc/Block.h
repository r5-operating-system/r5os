/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_BLOCK_H
#define _R5_BLOCK_H


#include <SupportDefs.h>


class BMessage;


namespace BDocumentKit {


enum block_kind {
	B_PARAGRAPH_BLOCK	= 1,
	// Tables, images and lists come in later rounds. A block of a kind
	// this library does not know is kept as it was read and written back
	// unchanged.
	B_UNKNOWN_BLOCK		= 0
};


// One block of a section: a paragraph now; a table or an image later.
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


}	// namespace BDocumentKit


#endif	// _R5_BLOCK_H
