/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Document Kit (libr5doc.so, namespace BDocumentKit): the constants and
 * plain structures of the R5 base format for documents. This is a fixed
 * contract (docs/LIBR5.md, "Document Kit"): values are only added, never
 * changed. A structure grows into its reserved words. Format version 5
 * also adds fields after those words, because one reserved word cannot
 * hold character spacing and position, or a paragraph border. Writan is
 * not in production, so that growth is still allowed.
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
	R5_DOCUMENT_FORMAT_VERSION = 7
	// 2: styles, lists, headers and footers, page number fields, tables
	// and images.
	// 3: columns, links, bookmarks, cross-references, footnotes and
	// endnotes, tables of contents.
	// 4: tracked changes and comments.
	// 5: hidden text, capitals, character spacing and position,
	// contextual spacing, paragraph borders and shading, first-page and
	// even-page headers and footers, more fields, list patterns,
	// subject and keywords, a row's height; what a translator kept as
	// read, right-to-left paragraphs and a watermark.
	// 6: floating pictures: square, tight, behind and in front of the
	// text, placed relative to the paragraph, the margins or the page.
	// 7: equations (BEquation, B_FIELD_EQUATION).
};

// The BFS attributes of a document. Writan writes them on save, a translator
// when it reads. Tracker shows them as columns and a query finds them.
#define R5_DOCUMENT_ATTR_TITLE		"Document:Title"		// B_STRING_TYPE
#define R5_DOCUMENT_ATTR_AUTHOR		"Document:Author"		// B_STRING_TYPE
#define R5_DOCUMENT_ATTR_PAGES		"Document:Pages"		// B_INT32_TYPE
#define R5_DOCUMENT_ATTR_WORDS		"Document:Words"		// B_INT32_TYPE
#define R5_DOCUMENT_ATTR_LANGUAGE	"Document:Language"		// B_STRING_TYPE
#define R5_DOCUMENT_ATTR_STATUS		"Document:Status"		// B_STRING_TYPE

// Page numbers a program that lays the document out hands to a writing
// translator in the extension message of Translate() (4 Dec 2026), so a
// table of contents and a page cross-reference are saved with their
// numbers. Three B_INT32_TYPE arrays of the same length for the headings of
// the body (section, block in it, the page number shown there), and two for
// the bookmarks (bookmark ID, page number). A translator that finds none
// writes the fields without a number, as before.
#define R5_DOCUMENT_PAGES_HEADING_SECTION	"r5:heading section"
#define R5_DOCUMENT_PAGES_HEADING_BLOCK		"r5:heading block"
#define R5_DOCUMENT_PAGES_HEADING_PAGE		"r5:heading page"
#define R5_DOCUMENT_PAGES_BOOKMARK			"r5:bookmark"
#define R5_DOCUMENT_PAGES_BOOKMARK_PAGE		"r5:bookmark page"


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
	// Format version 2:
	int32			style;			// character style ID, 0 for none
	uint32			direct;			// the B_CHARACTER_* fields set by hand,
									// which a style does not change
	int32			field;			// document_field; the run's text is
									// then one U+FFFC
	// Format version 3:
	int32			link;			// link ID (BDocument::LinkAt()), 0 none
	int32			field_target;	// of B_FIELD_REFERENCE: a bookmark ID;
									// of B_FIELD_NOTE and B_FIELD_BOOKMARK:
									// the note or bookmark ID
	int32			field_form;		// of B_FIELD_REFERENCE: reference_form
	// Format version 4:
	int32			change;			// tracked change ID
									// (BDocument::GetChange()), 0 none
	uint32			_reserved[1];
	// Format version 5:
	uint32			flags;			// B_CHAR_HIDDEN, B_CHAR_SMALL_CAPS,
									// B_CHAR_ALL_CAPS
	float			spacing;		// extra points after each character
	float			position;		// points above the baseline; negative
									// is lowered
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
	B_CHARACTER_ALL			= 0x01ff,
	// Format version 2; not part of B_CHARACTER_ALL.
	B_CHARACTER_STYLE		= 0x0200,
	B_CHARACTER_DIRECT		= 0x0400,
	B_CHARACTER_FIELD		= 0x0800,	// field, field_target, field_form
	// Format version 3; not part of B_CHARACTER_ALL.
	B_CHARACTER_LINK		= 0x1000,
	// Format version 4; not part of B_CHARACTER_ALL.
	B_CHARACTER_CHANGE		= 0x2000,
	// Format version 5; not part of B_CHARACTER_ALL.
	B_CHARACTER_FLAGS		= 0x4000,	// flags
	B_CHARACTER_SPACING		= 0x8000,
	B_CHARACTER_POSITION	= 0x10000,
	// Format version 7: every part of the look a style or a direct
	// format may set, B_CHARACTER_ALL and the version 5 parts.
	B_CHARACTER_LOOK		= 0x01ff | 0x4000 | 0x8000 | 0x10000
};


// Format version 5. On character_attributes::flags.
enum {
	B_CHAR_HIDDEN			= 0x0001,	// kept, not drawn
	B_CHAR_SMALL_CAPS		= 0x0002,
	B_CHAR_ALL_CAPS			= 0x0004
};


// What a field in the text shows. The layout draws its value.
enum document_field {
	B_FIELD_NONE			= 0,
	B_FIELD_PAGE_NUMBER		= 1,
	B_FIELD_PAGE_COUNT		= 2,
	// Format version 3:
	B_FIELD_BOOKMARK		= 3,	// a named place; shows nothing
	B_FIELD_REFERENCE		= 4,	// shows something of a bookmark
	B_FIELD_NOTE			= 5,	// the number of a footnote or endnote
	// Format version 4: where the text of a comment begins and ends
	// (field_target: the comment ID); they show nothing.
	B_FIELD_COMMENT_START	= 6,
	B_FIELD_COMMENT_END		= 7,
	// Format version 5. The layout fills these in; a writer stores the
	// field, not the text it showed.
	B_FIELD_DATE			= 8,
	B_FIELD_TIME			= 9,
	B_FIELD_AUTHOR			= 10,
	B_FIELD_TITLE			= 11,
	B_FIELD_FILE_NAME		= 12,
	// Format version 5: something a translator read and kept as it was
	// (BDocument::AddKept(); field_target is its ID). B_FIELD_KEPT shows
	// the kept text. B_FIELD_KEPT_START and B_FIELD_KEPT_END show nothing:
	// the text between them is a Word field's result, a content control or
	// a form field the person can still edit.
	B_FIELD_KEPT			= 13,
	B_FIELD_KEPT_START		= 14,
	B_FIELD_KEPT_END		= 15,
	// Format version 7: an equation in the text (BDocument::AddEquation();
	// field_target is its ID). The layout draws the equation.
	B_FIELD_EQUATION		= 16
};


// What a kept piece is (format version 5, BDocument::AddKept()).
enum {
	B_KEPT_BLOCK			= 0x0001,	// it stands for a whole paragraph
										// (or, as a range, whole paragraphs)
	B_KEPT_EQUATION			= 0x0002,	// an equation: "docx" Office Math,
										// "odt" MathML
	B_KEPT_FIELD			= 0x0004,	// a range: a field and its result
	B_KEPT_CONTROL			= 0x0008,	// a range: a content control
	B_KEPT_FORM				= 0x0010	// a form field: a check box or a
										// list shows its value as the text
};


// What a tracked change did (format version 4). A change can be an
// insertion or a deletion, and a change of format as well.
enum {
	B_CHANGE_INSERT			= 0x0001,	// the text, or the paragraph end, was
										// added
	B_CHANGE_DELETE			= 0x0002,	// it was deleted; it stays until the
										// change is accepted
	B_CHANGE_FORMAT			= 0x0004	// its look changed; the change keeps
										// the look before
};


// What a cross-reference (B_FIELD_REFERENCE) shows of its bookmark.
enum reference_form {
	B_REFERENCE_PAGE		= 0,	// the page number
	B_REFERENCE_TEXT		= 1,	// the text of its paragraph
	B_REFERENCE_DIRECTION	= 2		// "above" or "below"
};


enum note_kind {
	B_FOOTNOTE				= 0,	// at the foot of its page
	B_ENDNOTE				= 1		// at the end of the document
};


struct paragraph_attributes {
	int32			alignment;		// paragraph_alignment
	float			line_spacing;	// a multiple of the line height, 1.0
	float			space_before;	// points
	float			space_after;	// points
	float			left_indent;	// points, from the left margin
	float			right_indent;	// points, from the right margin
	float			first_line_indent;	// points, relative to left_indent
	// Format version 2:
	int32			style;			// paragraph style ID, 0 for none
	uint32			direct;			// the B_PARAGRAPH_* fields set by hand
	int32			list;			// list ID, 0 for none
	int32			list_level;		// 0 to B_LIST_LEVELS - 1
	uint32			flags;			// B_PAGE_BREAK_BEFORE, B_KEEP_WITH_NEXT
	// Format version 4:
	int32			change;			// tracked change ID of the paragraph:
									// its end was added or deleted, or its
									// look changed; 0 none
	uint32			_reserved[2];
	// Format version 5:
	rgb_color		shading;		// alpha 0: none
	uint32			border;			// B_BORDER_*
	rgb_color		border_color;
	float			border_width;	// points; 0 with a border means a hairline
};


enum {
	B_PAGE_BREAK_BEFORE			= 0x0001,
	B_KEEP_WITH_NEXT			= 0x0002,
	// Format version 3:
	B_COLUMN_BREAK_BEFORE		= 0x0004,
	// Not hyphenated when the document is (BDocument::Hyphenation()).
	B_DONT_HYPHENATE			= 0x0008,
	// Format version 5: space before and after is dropped between two
	// paragraphs of the same style that both have this flag.
	B_CONTEXTUAL_SPACING		= 0x0010,
	// Format version 5: the paragraph runs from right to left, whatever
	// its first letter, and its alignment is mirrored.
	B_RIGHT_TO_LEFT				= 0x0020
};


// Which sides of a paragraph have a border (format version 5).
enum {
	B_BORDER_TOP				= 0x0001,
	B_BORDER_LEFT				= 0x0002,
	B_BORDER_BOTTOM				= 0x0004,
	B_BORDER_RIGHT				= 0x0008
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
	B_PARAGRAPH_ALL				= 0x007f,
	// Format version 2; not part of B_PARAGRAPH_ALL.
	B_PARAGRAPH_STYLE			= 0x0080,
	B_PARAGRAPH_LIST			= 0x0100,	// list and list_level
	B_PARAGRAPH_FLAGS			= 0x0200,
	B_PARAGRAPH_DIRECT			= 0x0400,
	// Format version 4; not part of B_PARAGRAPH_ALL.
	B_PARAGRAPH_CHANGE			= 0x0800,
	// Format version 5; not part of B_PARAGRAPH_ALL.
	B_PARAGRAPH_SHADING			= 0x1000,
	B_PARAGRAPH_BORDER			= 0x2000,	// border, border_color, border_width
	// Format version 7: every part of the look a style or a direct
	// format may set, B_PARAGRAPH_ALL, the flags and the version 5 parts.
	B_PARAGRAPH_LOOK			= 0x007f | 0x0200 | 0x1000 | 0x2000
};


enum style_kind {
	B_PARAGRAPH_STYLE_KIND		= 1,
	B_CHARACTER_STYLE_KIND		= 2
};


enum list_kind {
	B_BULLET_LIST				= 0,
	B_NUMBERED_LIST				= 1
};


enum number_style {
	B_NUMBER_DECIMAL			= 0,	// 1, 2, 3
	B_NUMBER_LOWER_ALPHA		= 1,	// a, b, c
	B_NUMBER_UPPER_ALPHA		= 2,	// A, B, C
	B_NUMBER_LOWER_ROMAN		= 3,	// i, ii, iii
	B_NUMBER_UPPER_ROMAN		= 4,	// I, II, III
	// Format version 5:
	B_NUMBER_DECIMAL_ZERO		= 5		// 01, 02, ... 10
};


enum {
	B_LIST_LEVELS				= 9
};


// One level of a list. Lengths are in points.
struct list_format {
	int32			kind;			// list_kind
	int32			number_style;	// number_style, for a numbered list
	int32			start;			// the first number, 1
	char			text[8];		// UTF-8: the bullet, or what follows
									// the number ("." for "1.")
	float			indent;			// of the text, from the left margin
	float			hanging;		// of the label, back from indent
	// Format version 5, in what was reserved (the struct stays the same
	// size): a label such as "%1.%2.". Empty means the number of this
	// level, then `text`.
	char			pattern[24];
	uint32			_reserved[2];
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
	// Format version 2:
	int32			first_page_number;	// 0: on from the section before
	uint32			flags;			// B_PAGE_HEADER, B_PAGE_FOOTER
	// Format version 3:
	int32			columns;		// of the body text, 1 to 4
	float			column_spacing;	// between columns
	uint32			_reserved[4];
};


enum {
	B_PAGE_HEADER		= 0x0001,	// the pages show the section's header
	B_PAGE_FOOTER		= 0x0002,	// and its footer
	// Format version 5:
	B_PAGE_TITLE		= 0x0004,	// the first page uses the first-page
									// header and footer
	B_PAGE_EVEN			= 0x0008	// an even page uses the even header
									// and footer
};


// A text watermark behind the text of every page (format version 5,
// BDocument::SetWatermark()).
struct watermark_format {
	font_family		family;			// "" takes the document default
	rgb_color		color;			// alpha below 255 is see-through
	float			width;			// of the box the text is stretched
	float			height;			// to, points; 0 for one that fits
									// the page
	uint32			flags;			// B_WATERMARK_DIAGONAL
	uint32			_reserved[4];
};


enum {
	B_WATERMARK_DIAGONAL	= 0x0001	// from lower left to upper right
};


// The flows of a section: the body, and the header and footer on its pages.
enum document_flow {
	B_BODY_FLOW			= 0,
	B_HEADER_FLOW		= 1,
	B_FOOTER_FLOW		= 2,
	// Format version 3: the text of a footnote or endnote, which
	// document_location::note names. It belongs to the document, not to a
	// section.
	B_NOTE_FLOW			= 3,
	// Format version 5: the first page of a section, and its even pages.
	B_HEADER_FIRST_FLOW	= 4,
	B_FOOTER_FIRST_FLOW	= 5,
	B_HEADER_EVEN_FLOW	= 6,
	B_FOOTER_EVEN_FLOW	= 7
};


// A place in the body text: the section, the block in it, and the byte
// offset in the block's UTF-8 text. Format version 1, kept as it shipped;
// a document_location also names the flow.
struct document_position {
	int32			section;
	int32			block;
	int32			offset;
};


struct document_range {
	document_position	start;
	document_position	end;
};


// A place in any flow (since format version 2): the section, the block in
// it, and the byte offset in the block's UTF-8 text. `flow` is the body,
// the header or the footer of the section. In a table, `block` is the
// table, `cell` the cell counted from 1 (0: not in a table) and
// `cell_block` the block in it. In a footnote or endnote, `flow` is
// B_NOTE_FLOW and `note` its ID; `section` is then not used.
struct document_location {
	int32			section;
	int32			block;
	int32			offset;
	int32			flow;			// document_flow
	int32			cell;
	int32			cell_block;
	int32			note;			// of B_NOTE_FLOW: the note ID (format
									// version 3)
	int32			_reserved[1];
};


// Two locations in one flow.
struct document_extent {
	document_location	start;
	document_location	end;
};


// The standard values. A program's settings may give others.
void	default_character_attributes(character_attributes* attributes);
void	default_paragraph_attributes(paragraph_attributes* attributes);
// A4 (595 x 842) or US Letter (612 x 792), portrait, margins of 2.5 cm
// (A4) or 1 inch (Letter).
void	default_page_setup(page_setup* setup, bool letter);
// A bullet list ("•", "◦", "▪") or a numbered list ("1.", "a.", "i."),
// nine levels.
void	default_list_format(list_format* levels, list_kind kind);
// Format version 5: light gray, see-through, diagonal, as large as fits.
void	default_watermark_format(watermark_format* format);

bool	operator==(const character_attributes& a,
			const character_attributes& b);
bool	operator!=(const character_attributes& a,
			const character_attributes& b);
bool	operator==(const paragraph_attributes& a,
			const paragraph_attributes& b);
bool	operator==(const page_setup& a, const page_setup& b);
int		compare_positions(const document_position& a,
			const document_position& b);
// The index of the position's block in the flow it is in: `cell_block` in a
// table cell, else `block`.
int32	position_block(const document_location& position);

// Since format version 2.
int		compare_positions(const document_location& a,
			const document_location& b);


}	// namespace BDocumentKit


#endif	// _R5_DOCUMENT_DEFS_H
