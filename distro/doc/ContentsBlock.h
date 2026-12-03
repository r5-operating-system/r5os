/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_CONTENTS_BLOCK_H
#define _R5_CONTENTS_BLOCK_H


#include <document/Block.h>


namespace BDocumentKit {


enum {
	B_CONTENTS_PAGE_NUMBERS		= 0x0001,	// each entry with its page
	B_CONTENTS_DOT_LEADERS		= 0x0002,	// dots up to the page number
	B_CONTENTS_LINKS			= 0x0004	// an entry goes to its heading
};


struct contents_format {
	int32			levels;			// headings 1 to `levels` (1 to 3)
	uint32			flags;			// B_CONTENTS_PAGE_NUMBERS, ...
	uint32			_reserved[6];
};


void	default_contents_format(contents_format* format);


// A table of contents (format version 3). It keeps only how it looks; its
// entries are made from the paragraphs in the styles "Heading 1" to
// "Heading <levels>" each time a program lays out the document, so it is
// always up to date.
class BContentsBlock : public BBlock {
public:
								BContentsBlock();
								BContentsBlock(const BContentsBlock& other);
	virtual						~BContentsBlock();

			const char*			Title() const;
			void				SetTitle(const char* title);
			const contents_format& Format() const;
			void				SetFormat(const contents_format& format);

	virtual	BBlock*				Clone() const;
	virtual	status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

private:
			BContentsBlock&		operator=(const BContentsBlock&);

			struct Private;

			Private*			fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_CONTENTS_BLOCK_H
