/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_CARD_DRAWING_H
#define _R5_CARD_DRAWING_H


#include <GraphicsDefs.h>
#include <String.h>


#include <Rect.h>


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
//	A line break starts a new line; a run of them gives one empty line.
//	The last line takes the rest and ends in an ellipsis when it is too
//	long. Returns the number of lines.
int32		r5ui_wrap_text(const char* text, const BFont& font, float width,
				BString* lines, int32 maxLines);

//!	A tag (the "Not available yet" pill of BChoiceCard, the tags of
//	BActionCard): \a frame filled with \a fill, round when \a round, and
//	\a label in \a font, \a textColor, \a padLeft from the left, centered
//	in height. The view's font, drawing mode and low color are put back.
void		r5ui_draw_tag(BView* view, BRect frame, const char* label,
				const BFont& font, float padLeft, rgb_color fill,
				rgb_color textColor, bool round);


//!	A 1 pixel line round \a frame in the view's high color: 4 on and 3 off
//	on the straight sides, the corners of \a radius solid. The dash of the
//	Theme page's "Save as theme…" card (BChoiceCard::SetDashedBorder(),
//	BCardStrip's end card). The view's state is put back.
void		r5ui_stroke_dashed_round(BView* view, BRect frame, float radius);


//!	 frame filled round ( radius; 0 is square) with  color, the edge
//	pixels blended with what is under them (B_OP_ALPHA, B_PIXEL_ALPHA,
//	B_ALPHA_COMPOSITE). In B_OP_COPY Painter blends an antialiased edge with
//	the view's low color instead, which gave light or dark corners on a view
//	whose low color is not the color under it (w39). The high color is left
//	at  color; the drawing and blending modes are put back.
void		r5ui_fill_round_rect(BView* view, BRect frame, float radius,
				rgb_color color);

//!	The same for an ellipse in  frame.
void		r5ui_fill_ellipse(BView* view, BRect frame, rgb_color color);

//!	The same for an ellipse round  center.
void		r5ui_fill_ellipse(BView* view, BPoint center, float radiusX,
				float radiusY, rgb_color color);


}	// namespace BAppearanceKit


#endif	// _R5_CARD_DRAWING_H
