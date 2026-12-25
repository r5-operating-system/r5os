/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the game's pictures, from EGAHEAD.CK1, EGALATCH.CK1 and
 * EGASPRIT.CK1. A pixel is one of the sixteen EGA colours, or clear.
 */
#ifndef PICTURE_SET_H
#define PICTURE_SET_H


#include "ByteReader.h"


namespace TinRocket {


static const uint8_t kClearPixel = 255;


struct Picture {
								Picture();

			int32_t				width;
			int32_t				height;
			ByteVector			pixels;

			// The part that touches things, in pixels, right and bottom
			// included.
			int32_t				left;
			int32_t				top;
			int32_t				right;
			int32_t				bottom;
};


class PictureSet {
public:
			// False when the files are not those of the game, or have fewer
			// pictures than it uses.
			bool				Load(const ByteVector& head,
									const ByteVector& tiles,
									const ByteVector& sprites);

			// NULL for a number that is not there.
			const Picture*		Letter(int32_t index) const;
			const Picture*		Tile(int32_t index) const;
			const Picture*		Bitmap(int32_t index) const;
			const Picture*		Sprite(int32_t index) const;

			int32_t				CountTiles() const
									{ return (int32_t)fTiles.size(); }

private:
			std::vector<Picture> fLetters;
			std::vector<Picture> fTiles;
			std::vector<Picture> fBitmaps;
			std::vector<Picture> fSprites;
};


}	// namespace TinRocket


#endif	// PICTURE_SET_H
