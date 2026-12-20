/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BPixelFont: R5's 5 x 7 pixel font for games, drawn as sharp
 * squares (docs/LIBR5.md, "Game Kit"; R5Book game-kit.html). libr5game.so.
 * Capitals, digits and a few signs; a lowercase letter is drawn as its
 * capital, except the small "x" of "4x4". First user: Doubles.
 */
#ifndef _GAME_PIXEL_FONT_H
#define _GAME_PIXEL_FONT_H


#include <GraphicsDefs.h>
#include <Point.h>
#include <Rect.h>
#include <SupportDefs.h>


class BView;


namespace BGameKit {


class BPixelFont {
public:
	enum {
		B_PIXEL_GLYPH_WIDTH = 5,
		B_PIXEL_GLYPH_HEIGHT = 7,
		B_PIXEL_GLYPH_ADVANCE = 6
			// columns from one character to the next
	};

								// pixelSize: the side of one font pixel,
								// in view units. A whole number keeps the
								// squares sharp.
								BPixelFont(float pixelSize = 2);

			void				SetPixelSize(float pixelSize);
			float				PixelSize() const;

			// The shadow: the same squares, moved by offset (view units)
			// in shadowColor, drawn first. An alpha of 0 draws none.
			void				SetShadow(rgb_color shadowColor,
									float offset = 1);
			rgb_color			ShadowColor() const;
			float				ShadowOffset() const;

			// The width of the string, from the left of its first square to
			// the right of its last; the height of a line of capitals.
			float				StringWidth(const char* string) const;
			float				Height() const;

			// The squares of a character: seven rows, bit 4 the left
			// column. A character the font does not have is "?"; returns
			// false for it.
	static	bool				GetGlyph(uint32 character, uint8 rows[7]);
	static	bool				HasGlyph(uint32 character);

			// Draws the string (UTF-8) with its top left at `where`, in
			// color, with the shadow. The view's state is the same
			// afterwards.
			void				DrawString(BView* view, const char* string,
									BPoint where, rgb_color color) const;

			// The squares of the string at `where`, for a program that
			// draws them itself (with the GPU): up to maxCount of them in
			// squares, without the shadow. Returns how many the string has,
			// which may be more than maxCount.
			int32				GetSquares(const char* string, BPoint where,
									BRect* squares, int32 maxCount) const;

private:
			float				fPixelSize;
			rgb_color			fShadowColor;
			float				fShadowOffset;
			uint32				_reserved[4];
};


}	// namespace BGameKit


#endif	// _GAME_PIXEL_FONT_H
