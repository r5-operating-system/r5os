/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_CARD_DRAWING_H
#define _R5_CARD_DRAWING_H


#include <GraphicsDefs.h>
#include <String.h>


class BFont;
class BView;


namespace BAppearanceKit {


// What BCard, BActionCard and BChoiceCard draw alike. Inside libr5ui only;
// not installed.

//!	The face of a document card: the document color, or a lighter panel in
//	a dark theme.
rgb_color	r5ui_card_face();

//!	The color around a card's rounded corners: the parent's view color, or
//	the panel color.
rgb_color	r5ui_card_backdrop(const BView* card);

//!	Breaks \a text at spaces into at most \a maxLines lines of \a width.
//	The last line takes the rest and ends in an ellipsis when it is too
//	long. Returns the number of lines.
int32		r5ui_wrap_text(const char* text, const BFont& font, float width,
				BString* lines, int32 maxLines);


}	// namespace BAppearanceKit


#endif	// _R5_CARD_DRAWING_H
