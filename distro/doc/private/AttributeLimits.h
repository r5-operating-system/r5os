/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_ATTRIBUTE_LIMITS_H
#define _R5_ATTRIBUTE_LIMITS_H


// The ranges BParagraph::SetTo() reads from an R5DC file, for every other
// way in too: a translator, an edit, a style (review 2.18). A measure that
// is not a number, or out of range, gets the value SetTo() would give it,
// so the layout and the writers never see "nan" or "inf".

#include <document/DocumentDefs.h>
#include <document/DocumentLimits.h>


namespace BDocumentKit {


inline void
limit_character_attributes(character_attributes& c)
{
	if (!finite_in(c.size, 1, 1638))
		c.size = 12;
	c.spacing = finite_or(c.spacing, -100, 100, 0);
	c.position = finite_or(c.position, -1638, 1638, 0);
}


inline void
limit_paragraph_attributes(paragraph_attributes& a)
{
	a.line_spacing = finite_or(a.line_spacing, 0.1f, 100.0f, 1.0f);
	a.space_before = finite_or(a.space_before, 0, 1440, 0);
	a.space_after = finite_or(a.space_after, 0, 1440, 0);
	a.left_indent = finite_or(a.left_indent, -1440, 14400, 0);
	a.right_indent = finite_or(a.right_indent, -1440, 14400, 0);
	a.first_line_indent = finite_or(a.first_line_indent, -1440, 14400, 0);
	a.border_width = finite_or(a.border_width, 0, 100, 0);
}


}	// namespace BDocumentKit


#endif	// _R5_ATTRIBUTE_LIMITS_H
