/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/DocumentDefs.h>

#include <string.h>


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
		&& strcmp(a.language, b.language) == 0;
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
		&& a.first_line_indent == b.first_line_indent;
}


bool
operator==(const page_setup& a, const page_setup& b)
{
	return a.width == b.width && a.height == b.height
		&& a.orientation == b.orientation && a.top_margin == b.top_margin
		&& a.left_margin == b.left_margin
		&& a.bottom_margin == b.bottom_margin
		&& a.right_margin == b.right_margin;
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


}	// namespace BDocumentKit
