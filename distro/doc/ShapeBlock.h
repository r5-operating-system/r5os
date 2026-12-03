/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_SHAPE_BLOCK_H
#define _R5_SHAPE_BLOCK_H


#include <GraphicsDefs.h>

#include <document/Block.h>
#include <document/DocumentDefs.h>


namespace BDocumentKit {


class BFlow;


enum shape_kind {
	B_SHAPE_RECTANGLE	= 0,
	B_SHAPE_ELLIPSE		= 1,
	B_SHAPE_LINE		= 2,	// from the left top to the right bottom
	B_SHAPE_ARROW		= 3,	// a line with a head at its end
	B_SHAPE_TEXT_BOX	= 4		// a rectangle with text in it
};


enum {
	B_SHAPE_FLIP_LINE	= 0x0001	// a line or arrow from the left bottom
									// to the right top
};


struct shape_format {
	float			width;			// points on the page
	float			height;
	rgb_color		line_color;		// alpha 0: no line
	rgb_color		fill_color;		// alpha 0: no fill
	float			line_width;		// points
	int32			alignment;		// paragraph_alignment on its line
	uint32			flags;			// B_SHAPE_FLIP_LINE
	uint32			_reserved[6];
};


void	default_shape_format(shape_kind kind, shape_format* format);


// A shape on a line of its own (format version 3, round 3b). A text box
// keeps its text as a flow; a location in it has `cell` 1, like a table
// cell, and `cell_block` the block in it.
class BShapeBlock : public BBlock {
public:
								BShapeBlock(shape_kind kind,
									const character_attributes& text);
								BShapeBlock(const BShapeBlock& other);
	virtual						~BShapeBlock();

			status_t			InitCheck() const;

			shape_kind			ShapeKind() const;
			void				SetShapeKind(shape_kind kind);
			const shape_format&	Format() const;
			void				SetFormat(const shape_format& format);

			// The text of a text box; empty (one paragraph) for the other
			// kinds.
			BFlow*				Flow() const;

			// For a screen reader, PDF and ODT.
			const char*			AltText() const;
			void				SetAltText(const char* text);

	virtual	BBlock*				Clone() const;
	virtual	status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

private:
			BShapeBlock&		operator=(const BShapeBlock&);

			struct Private;

			Private*			fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_SHAPE_BLOCK_H
