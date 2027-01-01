/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A button of the player: a line symbol on the theme's own button, all of
 * them of one size. Without a face for the speaker.
 */
#ifndef TRANSPORT_BUTTON_H
#define TRANSPORT_BUTTON_H


#include <Button.h>
#include <R5Icons.h>


class TransportButton : public BButton {
public:
								TransportButton(const char* name,
									r5_glyph glyph, const char* toolTip,
									BMessage* message, bool hasFace = true);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			void				SetGlyph(r5_glyph glyph);
			// Blue: what it stands for is on.
			void				SetOn(bool on);
			// For the bar over a film, dark in every theme.
			void				SetDark(bool dark);
			void				SetScale(float scale);

	// At font size 12
	static	const float			kWidth;
	static	const float			kFlatWidth;
	static	const float			kHeight;

private:
			r5_glyph			fGlyph;
			bool				fHasFace;
			bool				fOn;
			bool				fDark;
			bool				fHover;
			float				fScale;
};


// Pixels at font size 12 to pixels now, whole ones.
float player_pixels(float size, float scale = 1);
// The colour of text and symbols on the low colour of the view.
rgb_color player_ink(const BView* view);


#endif	// TRANSPORT_BUTTON_H
