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
	B_IMAGE_WRAP_TOP_BOTTOM		= 3		// text above and below only
};


enum {
	B_IMAGE_KEEP_PROPORTIONS	= 0x0001,
	B_IMAGE_MOVES_WITH_TEXT		= 0x0002
};


struct image_format {
	float			width;			// points on the page
	float			height;
	int32			wrap;			// image_wrap
	int32			alignment;		// paragraph_alignment, for inline
	uint32			flags;			// B_IMAGE_KEEP_PROPORTIONS, ...
	uint32			_reserved[6];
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
