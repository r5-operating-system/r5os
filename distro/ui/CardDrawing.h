/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_CARD_DRAWING_H
#define _R5_CARD_DRAWING_H


#include <GraphicsDefs.h>
#include <String.h>


#include <Rect.h>
#include <Size.h>


class BBitmap;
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


//!	A round fill (radius 0 is square) in a color: the public
//	r5_fill_round_rect() (R5UI.h) after SetHighColor(color). The edge blends
//	with what is under it, not with the low color (w39).
void		r5ui_fill_round_rect(BView* view, BRect frame, float radius,
				rgb_color color);

//!	A round face with a line round it, as the control look draws a text
//	field: \a frame filled with \a line, then the frame inset by \a width
//	filled with \a face (radius minus \a width). A 1 px StrokeRoundRect()
//	puts the arcs over two pixel rows, so its corners came out paler than
//	its sides; this way corners and sides are the same. \a face must be
//	opaque, because it is drawn over the line.
void		r5ui_fill_framed(BView* view, BRect frame, float radius,
				rgb_color line, rgb_color face, float width = 1);

//!	The keyboard focus of a card, chosen or not (owner, 24 Dec 2026, #5810):
//	a 1 pixel ring in the keyboard navigation color inside the card, 4 from
//	its edge at 12 points, its corners following \a radius, the card's own
//	corner. The border keeps saying whether the card is chosen. Drawn right
//	after the face and before the content, because the inside is filled with
//	\a face again. Returns the frame inside the ring, with 1 pixel of face
//	between them, for a card whose picture has to stay clear of it.
BRect		r5ui_draw_card_focus(BView* view, BRect frame, float radius,
				rgb_color face);

//!	The corner radius of r5ui_draw_card_focus()'s returned frame.
float		r5ui_card_focus_radius(float radius);

//!	The same for an ellipse in a frame.
void		r5ui_fill_ellipse(BView* view, BRect frame, rgb_color color);

//!	The same for an ellipse round a center.
void		r5ui_fill_ellipse(BView* view, BPoint center, float radiusX,
				float radiusY, rgb_color color);


// The card of BCardStrip, also drawn by BChoiceCard::SetPictureBeside()
// (#4996, the Wallpaper page): one routine, so the two look the same.

//!	The strip's unit: the plain font size over 13.
float		r5ui_strip_unit();

//!	The line round a strip card; lighter in dark mode.
rgb_color	r5ui_strip_border();

//!	The subtitle's color: the document text mixed into its background.
rgb_color	r5ui_strip_quiet_text();

//!	The subtitle's font: the plain font at 0.88.
BFont		r5ui_strip_small_font();

//!	The corner of a strip card: 8 at 12 points under R5 Modern, else a
//	quarter of the font size.
float		r5ui_strip_corner();

//!	The face of a strip card in  frame: the document background, filled
//	lightly with the accent and ringed 2 pixels in it when \a selected (with
//	the focus ring inside when \a focused too), else a 1 pixel line.
//	Returns the face color, for the text's low color.
rgb_color	r5ui_draw_strip_card_face(BView* view, BRect frame, bool selected,
				bool focused);

//!	The content of a strip card:  picture kept in shape, never made
//	larger, centred in a box of  pictureSize at the left; the bold title
//	and the subtitle in the small font beside it, one line each, cut with
//	an ellipsis.  base is the face color.
void		r5ui_draw_strip_card_content(BView* view, BRect frame,
				rgb_color base, const BBitmap* picture, BSize pictureSize,
				const char* title, const char* subtitle);


}	// namespace BAppearanceKit


#endif	// _R5_CARD_DRAWING_H
