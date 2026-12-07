/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_IMAGE_BLOCK_H
#define _R5_IMAGE_BLOCK_H


#include <document/Block.h>


namespace BDocumentKit {


enum image_wrap {
	B_IMAGE_WRAP_INLINE			= 0,	// on a line of its own, in the text
	B_IMAGE_WRAP_SQUARE_LEFT	= 1,	// at the left, text beside it
	B_IMAGE_WRAP_SQUARE_RIGHT	= 2,	// at the right, text beside it
	B_IMAGE_WRAP_TOP_BOTTOM		= 3,	// text above and below only
	// Format version 6.
	B_IMAGE_WRAP_SQUARE			= 4,	// text beside its box, on the side
										// with more room
	B_IMAGE_WRAP_TIGHT			= 5,	// text beside the picture's outline
	B_IMAGE_WRAP_BEHIND			= 6,	// under the text, which ignores it
	B_IMAGE_WRAP_IN_FRONT		= 7		// over the text, which ignores it
};


// The sides of a square or tight picture the text runs on (format version
// 6). Writan runs one line on one side: on both sides and the largest side
// it takes the side with more room.
enum image_wrap_side {
	B_IMAGE_SIDE_BOTH			= 0,
	B_IMAGE_SIDE_LEFT			= 1,	// left of the picture only
	B_IMAGE_SIDE_RIGHT			= 2,	// right of the picture only
	B_IMAGE_SIDE_LARGEST		= 3
};


// What a placed picture's offsets are measured from (format version 6).
enum image_relative {
	B_IMAGE_RELATIVE_PARAGRAPH	= 0,	// its paragraph (horizontally the
										// column)
	B_IMAGE_RELATIVE_MARGIN		= 1,	// the page's margins
	B_IMAGE_RELATIVE_PAGE		= 2		// the edge of the page
};


enum {
	B_IMAGE_KEEP_PROPORTIONS	= 0x0001,
	B_IMAGE_MOVES_WITH_TEXT		= 0x0002,
	B_IMAGE_POSITIONED			= 0x0004,	// at x and y, not by the alignment
											// (format version 6)
	B_IMAGE_ALIGNED				= 0x0008	// placed, but across by the alignment
											// in `horizontal`, not at x (format
											// version 6)
};


struct image_format {
	float			width;			// points on the page
	float			height;
	int32			wrap;			// image_wrap
	int32			alignment;		// paragraph_alignment, for inline
	uint32			flags;			// B_IMAGE_KEEP_PROPORTIONS, ...
	// Format version 6: where a floating picture is (with
	// B_IMAGE_POSITIONED), points from the left and top of `horizontal` and
	// `vertical`. Without it a floating picture follows the alignment, at
	// the top of its paragraph.
	int32			horizontal;		// image_relative
	int32			vertical;		// image_relative
	float			x;
	float			y;
	int32			side;			// image_wrap_side
	uint32			_reserved[1];
};


void	default_image_format(image_format* format);


// A picture in the text. It keeps the file it came from, bytes and MIME
// type, so a JPEG stays a JPEG; a program decodes it with the Translation
// Kit (BTranslationUtils::GetBitmap()).
class BImageBlock : public BBlock {
public:
								BImageBlock();
								BImageBlock(const BImageBlock& other);
	virtual						~BImageBlock();

			status_t			SetData(const void* data, size_t size,
									const char* mimeType);
			const void*			Data() const;
			size_t				DataSize() const;
			const char*			MimeType() const;

			const image_format&	Format() const;
			void				SetFormat(const image_format& format);

			const char*			Caption() const;
			void				SetCaption(const char* caption);
			// Read aloud by a screen reader, written to PDF and ODT.
			const char*			AltText() const;
			void				SetAltText(const char* text);
			// A hash of every byte of the data, made when it is set: two
			// pictures that differ in one byte have different hashes.
			uint64				DataHash() const;

	virtual	BBlock*				Clone() const;
	virtual	status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

private:
			BImageBlock&		operator=(const BImageBlock&);

			struct Private;

			Private*			fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_IMAGE_BLOCK_H
