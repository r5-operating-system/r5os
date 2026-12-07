/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/DocumentDefs.h>

#include <string.h>

#include <algorithm>


namespace BDocumentKit {


void
default_character_attributes(character_attributes* attributes)
{
	*attributes = character_attributes();
	strlcpy(attributes->family, "Noto Serif", sizeof(attributes->family));
	attributes->face = 0;
	attributes->size = 11.0f;
	attributes->color = make_color(0, 0, 0, 255);
	attributes->highlight = make_color(255, 255, 255, 0);
}


void
default_paragraph_attributes(paragraph_attributes* attributes)
{
	*attributes = paragraph_attributes();
	attributes->alignment = B_PARAGRAPH_ALIGN_LEFT;
	attributes->line_spacing = 1.15f;
	attributes->space_after = 8.0f;
}


void
default_page_setup(page_setup* setup, bool letter)
{
	*setup = page_setup();
	setup->orientation = B_PAGE_PORTRAIT;
	if (letter) {
		setup->width = 612;
		setup->height = 792;
		setup->top_margin = setup->left_margin = setup->bottom_margin
			= setup->right_margin = 72;
	} else {
		setup->width = 595;
		setup->height = 842;
		// 2.5 cm
		float margin = 2.5f / 2.54f * 72.0f;
		setup->top_margin = setup->left_margin = setup->bottom_margin
			= setup->right_margin = margin;
	}
	setup->columns = 1;
	setup->column_spacing = 36;	// 1.27 cm, half an inch
}


void
default_list_format(list_format* levels, list_kind kind)
{
	static const char* kBullets[] = { "\xE2\x80\xA2", "\xE2\x97\xA6",
		"\xE2\x96\xAA" };
	static const int32 kNumbers[] = { B_NUMBER_DECIMAL, B_NUMBER_LOWER_ALPHA,
		B_NUMBER_LOWER_ROMAN };
	for (int32 i = 0; i < B_LIST_LEVELS; i++) {
		list_format& level = levels[i];
		level = list_format();
		level.kind = kind;
		level.start = 1;
		// 0.63 cm per level, as Word and LibreOffice.
		level.indent = 18.0f * (i + 1);
		level.hanging = 18.0f;
		if (kind == B_BULLET_LIST) {
			level.number_style = B_NUMBER_DECIMAL;
			strlcpy(level.text, kBullets[i % 3], sizeof(level.text));
		} else {
			level.number_style = kNumbers[i % 3];
			strlcpy(level.text, ".", sizeof(level.text));
		}
	}
}


void
default_watermark_format(watermark_format* format)
{
	*format = watermark_format();
	format->color = make_color(192, 192, 192, 128);
	format->width = 0;
	format->height = 0;
	format->flags = B_WATERMARK_DIAGONAL;
}


static bool
same_color(const rgb_color& a, const rgb_color& b)
{
	return a.red == b.red && a.green == b.green && a.blue == b.blue
		&& a.alpha == b.alpha;
}


bool
operator==(const character_attributes& a, const character_attributes& b)
{
	return strcmp(a.family, b.family) == 0 && a.face == b.face
		&& a.size == b.size && same_color(a.color, b.color)
		&& (same_color(a.highlight, b.highlight)
			|| (a.highlight.alpha == 0 && b.highlight.alpha == 0))
		&& strcmp(a.language, b.language) == 0 && a.style == b.style
		&& a.direct == b.direct && a.field == b.field && a.link == b.link
		&& a.field_target == b.field_target && a.field_form == b.field_form
		&& a.change == b.change && a.flags == b.flags
		&& a.spacing == b.spacing && a.position == b.position;
}


bool
operator!=(const character_attributes& a, const character_attributes& b)
{
	return !(a == b);
}


bool
operator==(const paragraph_attributes& a, const paragraph_attributes& b)
{
	return a.alignment == b.alignment && a.line_spacing == b.line_spacing
		&& a.space_before == b.space_before && a.space_after == b.space_after
		&& a.left_indent == b.left_indent && a.right_indent == b.right_indent
		&& a.first_line_indent == b.first_line_indent && a.style == b.style
		&& a.direct == b.direct && a.list == b.list
		&& a.list_level == b.list_level && a.flags == b.flags
		&& a.change == b.change && same_color(a.shading, b.shading)
		&& a.border == b.border && same_color(a.border_color, b.border_color)
		&& a.border_width == b.border_width;
}


bool
operator==(const page_setup& a, const page_setup& b)
{
	return a.width == b.width && a.height == b.height
		&& a.orientation == b.orientation && a.top_margin == b.top_margin
		&& a.left_margin == b.left_margin
		&& a.bottom_margin == b.bottom_margin
		&& a.right_margin == b.right_margin
		&& a.first_page_number == b.first_page_number && a.flags == b.flags
		&& std::max<int32>(1, a.columns) == std::max<int32>(1, b.columns)
		&& a.column_spacing == b.column_spacing;
}


int
compare_positions(const document_position& a, const document_position& b)
{
	if (a.section != b.section)
		return a.section < b.section ? -1 : 1;
	if (a.block != b.block)
		return a.block < b.block ? -1 : 1;
	if (a.offset != b.offset)
		return a.offset < b.offset ? -1 : 1;
	return 0;
}


int
compare_positions(const document_location& a, const document_location& b)
{
	// Review 4.18: a note belongs to the document, not to a section; two
	// places in notes compare by the note only.
	bool notes = a.flow == B_NOTE_FLOW && b.flow == B_NOTE_FLOW;
	if (!notes && a.section != b.section)
		return a.section < b.section ? -1 : 1;
	if (a.flow != b.flow)
		return a.flow < b.flow ? -1 : 1;
	if (a.note != b.note)
		return a.note < b.note ? -1 : 1;
	if (a.block != b.block)
		return a.block < b.block ? -1 : 1;
	if (a.cell != b.cell)
		return a.cell < b.cell ? -1 : 1;
	if (a.cell_block != b.cell_block)
		return a.cell_block < b.cell_block ? -1 : 1;
	if (a.offset != b.offset)
		return a.offset < b.offset ? -1 : 1;
	return 0;
}


int32
position_block(const document_location& position)
{
	return position.cell != 0 ? position.cell_block : position.block;
}


}	// namespace BDocumentKit
