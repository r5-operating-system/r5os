/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: one level's map, from a LEVELnn.CK1 file.
 */


#include "LevelMap.h"

#include "Unpack.h"


namespace TinRocket {


static const size_t kHeaderWords = 16;
static const int32_t kMaxSide = 1024;
static const size_t kMaxWords = 1024 * 1024;
	// the largest real map is 142 tiles wide and has 19728 words


LevelMap::LevelMap()
	:
	fWidth(0),
	fHeight(0)
{
}


bool
LevelMap::Load(const ByteVector& packed)
{
	fWidth = 0;
	fHeight = 0;
	fTiles.clear();
	fObjects.clear();

	std::vector<uint16_t> words;
	if (!unpack_words(packed, kMaxWords, words) || words.size() < kHeaderWords)
		return false;

	int32_t width = words[0];
	int32_t height = words[1];
	if (width < 1 || height < 1 || width > kMaxSide || height > kMaxSide)
		return false;
	size_t cells = (size_t)width * height;
	// The second layer starts at a whole number of paragraphs, so the first
	// may be longer than its cells.
	size_t layer = words[7] / 2;
	if (layer < cells || kHeaderWords + layer + cells > words.size())
		return false;

	fTiles.assign(words.begin() + kHeaderWords,
		words.begin() + kHeaderWords + cells);
	fObjects.assign(words.begin() + kHeaderWords + layer,
		words.begin() + kHeaderWords + layer + cells);
	fWidth = width;
	fHeight = height;
	return true;
}


int32_t
LevelMap::Tile(int32_t column, int32_t row) const
{
	return Contains(column, row) ? fTiles[(size_t)row * fWidth + column] : -1;
}


int32_t
LevelMap::Object(int32_t column, int32_t row) const
{
	return Contains(column, row) ? fObjects[(size_t)row * fWidth + column] : 0;
}


void
LevelMap::SetTile(int32_t column, int32_t row, int32_t tile)
{
	if (Contains(column, row))
		fTiles[(size_t)row * fWidth + column] = (uint16_t)tile;
}


}	// namespace TinRocket
