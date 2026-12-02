/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Document Kit (libr5doc.so, namespace BDocumentKit): the constants and
 * plain structures of the R5 base format for documents. This is a fixed
 * contract (docs/LIBR5.md, "Document Kit"): values are only added, never
 * changed, and a structure grows only into its reserved words.
 */
#ifndef _R5_DOCUMENT_DEFS_H
#define _R5_DOCUMENT_DEFS_H


#include <Font.h>
#include <GraphicsDefs.h>
#include <InterfaceDefs.h>
#include <SupportDefs.h>


namespace BDocumentKit {


// The type code of the R5 base format in the Translation Kit, as
// B_TRANSLATOR_BITMAP is for pictures and B_STYLED_TEXT_FORMAT for styled
// text. A translator for a document format turns its format into this one
// and back.
enum {
	R5_DOCUMENT_FORMAT = 'R5DC'
};

// The base format as a file: MIME type and extension.
#define R5_DOCUMENT_MIME_TYPE		"application/x-vnd.R5-document"
#define R5_DOCUMENT_EXTENSION		"r5doc"

// The version this library writes. A reader takes every version; a field it
// does not know is skipped, a field that is missing takes its default.
enum {
	R5_DOCUMENT_FORMAT_VERSION = 1
};

// The BFS attributes of a document. Quill writes them on save, a translator
// when it reads. Tracker shows them as columns and a query finds them.
#define R5_DOCUMENT_ATTR_TITLE		"Document:Title"		// B_STRING_TYPE
#define R5_DOCUMENT_ATTR_AUTHOR		"Document:Author"		// B_STRING_TYPE
#define R5_DOCUMENT_ATTR_PAGES		"Document:Pages"		// B_INT32_TYPE
#define R5_DOCUMENT_ATTR_WORDS		"Document:Words"		// B_INT32_TYPE
#define R5_DOCUMENT_ATTR_LANGUAGE	"Document:Language"		// B_STRING_TYPE
#define R5_DOCUMENT_ATTR_STATUS		"Document:Status"		// B_STRING_TYPE


// The 16 bytes in front of the flattened document, big-endian, as the
// stream header of B_STYLED_TEXT_FORMAT.
struct r5_document_header {
	uint32		magic;			// R5_DOCUMENT_FORMAT
	uint32		header_size;	// sizeof(r5_document_header), 16
	uint32		version;		// R5_DOCUMENT_FORMAT_VERSION of the writer
	uint32		data_size;		// bytes of the flattened BMessage after it
};


enum paragraph_alignment {
	B_PARAGRAPH_ALIGN_LEFT		= 0,
	B_PARAGRAPH_ALIGN_CENTER	= 1,
	B_PARAGRAPH_ALIGN_RIGHT		= 2,
	B_PARAGRAPH_ALIGN_JUSTIFY	= 3
	// For right-to-left text "left" is the start of the line: the layout
	// mirrors it with the paragraph's direction.
};


enum page_orientation {
	B_PAGE_PORTRAIT		= 0,
	B_PAGE_LANDSCAPE	= 1
};


enum tab_stop_kind {
	B_TAB_STOP_LEFT		= 0,
	B_TAB_STOP_CENTER	= 1,
	B_TAB_STOP_RIGHT	= 2,
	B_TAB_STOP_DECIMAL	= 3
};


// What a run of characters looks like. Lengths are in points (1/72 inch).
struct character_attributes {
	font_family		family;			// "" takes the document default
	uint16			face;			// B_BOLD_FACE, B_ITALIC_FACE,
									// B_UNDERSCORE_FACE, B_STRIKEOUT_FACE
	float			size;			// points
	rgb_color		color;			// the text colour
	rgb_color		highlight;		// alpha 0: no highlight
	char			language[16];	// BCP 47, "" for the document's
	uint32			_reserved[8];
};


// Which fields of character_attributes a change sets.
enum {
	B_CHARACTER_FAMILY		= 0x0001,
	B_CHARACTER_BOLD		= 0x0002,
	B_CHARACTER_ITALIC		= 0x0004,
	B_CHARACTER_UNDERLINE	= 0x0008,
	B_CHARACTER_STRIKEOUT	= 0x0010,
	B_CHARACTER_SIZE		= 0x0020,
	B_CHARACTER_COLOR		= 0x0040,
	B_CHARACTER_HIGHLIGHT	= 0x0080,
	B_CHARACTER_LANGUAGE	= 0x0100,
	B_CHARACTER_ALL			= 0x01ff
};


struct paragraph_attributes {
	int32			alignment;		// paragraph_alignment
	float			line_spacing;	// a multiple of the line height, 1.0
	float			space_before;	// points
	float			space_after;	// points
	float			left_indent;	// points, from the left margin
	float			right_indent;	// points, from the right margin
	float			first_line_indent;	// points, relative to left_indent
	uint32			_reserved[8];
};


// Which fields of paragraph_attributes a change sets.
enum {
	B_PARAGRAPH_ALIGNMENT		= 0x0001,
	B_PARAGRAPH_LINE_SPACING	= 0x0002,
	B_PARAGRAPH_SPACE_BEFORE	= 0x0004,
	B_PARAGRAPH_SPACE_AFTER		= 0x0008,
	B_PARAGRAPH_LEFT_INDENT		= 0x0010,
	B_PARAGRAPH_RIGHT_INDENT	= 0x0020,
	B_PARAGRAPH_FIRST_INDENT	= 0x0040,
	B_PARAGRAPH_ALL				= 0x007f
};


struct tab_stop {
	float			position;		// points from the left margin
	int32			kind;			// tab_stop_kind
};


// The page of a section. Lengths are in points.
struct page_setup {
	float			width;			// of the paper as it lies, so a
	float			height;			// landscape page is wider than high
	int32			orientation;	// page_orientation
	float			top_margin;
	float			left_margin;
	float			bottom_margin;
	float			right_margin;
	uint32			_reserved[8];
};


// A place in the text: the section, the block in it, and the byte offset
// in the block's UTF-8 text.
struct document_position {
	int32			section;
	int32			block;
	int32			offset;
};


struct document_range {
	document_position	start;
	document_position	end;
};


// The standard values. A program's settings may give others.
void	default_character_attributes(character_attributes* attributes);
void	default_paragraph_attributes(paragraph_attributes* attributes);
// A4 (595 x 842) or US Letter (612 x 792), portrait, margins of 2.5 cm
// (A4) or 1 inch (Letter).
void	default_page_setup(page_setup* setup, bool letter);

bool	operator==(const character_attributes& a,
			const character_attributes& b);
bool	operator!=(const character_attributes& a,
			const character_attributes& b);
bool	operator==(const paragraph_attributes& a,
			const paragraph_attributes& b);
bool	operator==(const page_setup& a, const page_setup& b);
int		compare_positions(const document_position& a,
			const document_position& b);


}	// namespace BDocumentKit


#endif	// _R5_DOCUMENT_DEFS_H
