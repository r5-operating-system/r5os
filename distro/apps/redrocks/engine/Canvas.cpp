/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The picture of the game.
 */


#include "Canvas.h"

#include <algorithm>


// The standard colours of an EGA card.
const uint32_t kColours[kColourCount] = {
	0x000000, 0x0000aa, 0x00aa00, 0x00aaaa,
	0xaa0000, 0xaa00aa, 0xaa5500, 0xaaaaaa,
	0x555555, 0x5555ff, 0x55ff55, 0x55ffff,
	0xff5555, 0xff55ff, 0xffff55, 0xffffff
};

static const uint32_t kTicksPerTilePicture = 16;


Canvas::Canvas()
	:
	fPixels(kViewWidth * kViewHeight, 0)
{
	ClearClip();
}


void
Canvas::Fill(uint8_t colour)
{
	std::fill(fPixels.begin(), fPixels.end(), colour);
}


void
Canvas::FillRect(int left, int top, int width, int height, uint8_t colour)
{
	const int right = std::min(left + width, fRight);
	const int bottom = std::min(top + height, fBottom);
	for (int y = std::max(top, fTop); y < bottom; y++) {
		for (int x = std::max(left, fLeft); x < right; x++)
			fPixels[y * kViewWidth + x] = colour;
	}
}


void
Canvas::SetClip(int left, int top, int width, int height)
{
	fLeft = std::max(left, 0);
	fTop = std::max(top, 0);
	fRight = std::min(left + width, kViewWidth);
	fBottom = std::min(top + height, kViewHeight);
}


void
Canvas::ClearClip()
{
	SetClip(0, 0, kViewWidth, kViewHeight);
}


void
Canvas::Draw(const Picture& picture, int x, int y)
{
	DrawTop(picture, x, y, picture.height);
}


void
Canvas::DrawTop(const Picture& picture, int x, int y, int rows)
{
	const int firstColumn = std::max(0, fLeft - x);
	const int lastColumn = std::min(picture.width, fRight - x);
	const int lastRow = std::min(std::min(picture.height, rows), fBottom - y);
	for (int row = std::max(0, fTop - y); row < lastRow; row++) {
		const uint8_t* from = &picture.pixels[row * picture.width];
		uint8_t* to = &fPixels[(y + row) * kViewWidth];
		for (int column = firstColumn; column < lastColumn; column++) {
			if (from[column] != kClear)
				to[x + column] = from[column];
		}
	}
}


void
Canvas::DrawText(const GameData& data, const std::string& text, int x, int y)
{
	int column = x;
	for (const char character : text) {
		if (character == '\r')
			continue;
		if (character == '\n') {
			column = x;
			y += 8;
			continue;
		}
		Draw(data.characters[(uint8_t)character], column, y);
		column += 8;
	}
}


// #pragma mark -


void
draw_world(Canvas& canvas, const GameData& data, const Level& level,
	int viewX, int viewY, uint32_t ticks, bool inFront)
{
	const int firstColumn = std::max(0, viewX) / kTilePixels;
	const int firstRow = std::max(0, viewY) / kTilePixels;
	for (int row = firstRow; row < level.height
			&& row * kTilePixels < viewY + kViewHeight; row++) {
		for (int column = firstColumn; column < level.width
				&& column * kTilePixels < viewX + kViewWidth; column++) {
			int tile = level.Tile(column, row);
			const TileInfo& info = data.tileInfo[tile];
			if (inFront && !info.IsInFront())
				continue;
			if (info.pictures > 1) {
				tile = info.first + (tile - info.first
					+ ticks / kTicksPerTilePicture) % info.pictures;
			}
			canvas.Draw(data.tiles[tile], column * kTilePixels - viewX,
				row * kTilePixels - viewY);
		}
	}
}


uint8_t
text_background(const GameData& data)
{
	return data.characters[' '].pixels[0];
}
