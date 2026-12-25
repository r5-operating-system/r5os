/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the picture the game draws, in the sixteen EGA colours.
 */
#ifndef CANVAS_H
#define CANVAS_H


#include "PictureSet.h"


namespace TinRocket {


class Canvas {
public:
	enum {
		kWidth	= 320,
		kHeight	= 200,
		kBlack	= 0,
		kWhite	= 15
	};

								Canvas();

			void				Fill(uint8_t color);
			// The left top at (x, y); parts outside the canvas are left
			// out. NULL draws nothing.
			void				Draw(const Picture* picture, int32_t x,
									int32_t y);

			const uint8_t*		Row(int32_t y) const
									{ return fPixels.data() + y * kWidth; }

			// Where the view of a map begins, in one direction, with `middle`
			// in the middle: a map has an edge of two tiles that never
			// shows.
	static	int32_t				ViewStart(int32_t middle, int32_t size,
									int32_t tiles);

private:
			ByteVector			fPixels;
};


}	// namespace TinRocket


#endif	// CANVAS_H
