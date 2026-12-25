/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the game's pictures.
 */


#include "PictureSet.h"

#include "Unpack.h"


namespace TinRocket {


namespace {


const size_t kMaxPlanes = 1024 * 1024;
	// bytes in one picture file; the real ones have 119680 and 31600
const int32_t kMaxPicture = 512;
	// pixels
const uint32_t kMaxPictures = 1024;

const uint32_t kLetterCount = 128;
const uint32_t kTileCount = 611;
const uint32_t kSpriteCount = 119;
	// what the game uses
const uint32_t kFacesPerSprite = 4;
	// each sprite is stored four times, moved by two pixels


// One of the two picture files: `count` colour planes of `planeSize` bytes.
struct Planes {
	const ByteVector&	data;
	size_t				planeSize;
	int32_t				count;
};


bool
decode(const Planes& planes, size_t offset, int32_t widthBytes, int32_t height,
	Picture& picture)
{
	if (widthBytes < 1 || height < 1 || widthBytes * 8 > kMaxPicture
		|| height > kMaxPicture)
		return false;
	size_t size = (size_t)widthBytes * height;
	if (offset > planes.planeSize || size > planes.planeSize - offset)
		return false;

	picture.width = widthBytes * 8;
	picture.height = height;
	picture.right = picture.width - 1;
	picture.bottom = height - 1;
	picture.pixels.assign(size * 8, 0);
	for (int32_t plane = 0; plane < planes.count; plane++) {
		const uint8_t* source = &planes.data[plane * planes.planeSize + offset];
		for (size_t i = 0; i < size * 8; i++) {
			if ((source[i / 8] & (0x80 >> (i % 8))) == 0)
				continue;
			// The fifth plane is the mask: a set bit is clear.
			if (plane == 4)
				picture.pixels[i] = kClearPixel;
			else
				picture.pixels[i] |= 1 << plane;
		}
	}
	return true;
}


bool
open_planes(const ByteVector& file, bool packed, size_t planeSize,
	int32_t count, ByteVector& data)
{
	if (planeSize == 0 || planeSize > kMaxPlanes / count)
		return false;
	if (!packed)
		data = file;
	else if (!unpack_lzw(file, kMaxPlanes, data))
		return false;
	return data.size() >= planeSize * count;
}


bool
decode_row(const Planes& planes, uint32_t count, size_t offset,
	int32_t widthBytes, int32_t height, std::vector<Picture>& pictures)
{
	pictures.resize(count);
	for (uint32_t i = 0; i < count; i++) {
		if (!decode(planes, offset + (size_t)i * widthBytes * height,
				widthBytes, height, pictures[i]))
			return false;
	}
	return true;
}


bool
decode_sprite(const ByteReader& head, size_t entry, const Planes& planes,
	size_t base, Picture& picture)
{
	if (!head.Has(entry, 16))
		return false;
	size_t offset = base + (size_t)head.Word(entry + 6) * 16
		+ head.Word(entry + 4);
	if (!decode(planes, offset, head.Word(entry), head.Word(entry + 2), picture))
		return false;

	// The touching part is kept in 1/256 pixel.
	int32_t left = head.Word(entry + 8) >> 8;
	int32_t top = head.Word(entry + 10) >> 8;
	int32_t right = head.Word(entry + 12) >> 8;
	int32_t bottom = head.Word(entry + 14) >> 8;
	if (right > left && bottom > top) {
		picture.left = left;
		picture.top = top;
		picture.right = right;
		picture.bottom = bottom;
	}
	return true;
}


const Picture*
picture_at(const std::vector<Picture>& pictures, int32_t index)
{
	if (index < 0 || (size_t)index >= pictures.size())
		return NULL;
	return pictures.data() + index;
}


}	// namespace


Picture::Picture()
	:
	width(0),
	height(0),
	left(0),
	top(0),
	right(0),
	bottom(0)
{
}


bool
PictureSet::Load(const ByteVector& headData, const ByteVector& tileData,
	const ByteVector& spriteData)
{
	ByteReader head(headData);
	if (!head.Has(0, 54))
		return false;
	size_t bitmapTable = head.Long(8);
	size_t spriteTable = head.Long(12);
	uint32_t letterCount = head.Word(16);
	uint32_t tileCount = head.Word(34);
	uint32_t bitmapCount = head.Word(40);
	uint32_t spriteCount = head.Word(46);
	uint16_t packed = head.Word(52);
	if (letterCount < kLetterCount || tileCount < kTileCount
		|| spriteCount < kSpriteCount || bitmapCount < 1
		|| letterCount > kMaxPictures || tileCount > kMaxPictures
		|| spriteCount > kMaxPictures || bitmapCount > kMaxPictures)
		return false;

	ByteVector data;
	if (!open_planes(tileData, (packed & 2) != 0, head.Long(0), 4, data))
		return false;
	Planes tilePlanes = { data, head.Long(0), 4 };
	if (!decode_row(tilePlanes, letterCount, head.Long(18), 1, 8, fLetters)
		|| !decode_row(tilePlanes, tileCount, head.Long(36), 2, 16, fTiles))
		return false;
	fBitmaps.resize(bitmapCount);
	for (uint32_t i = 0; i < bitmapCount; i++) {
		size_t entry = bitmapTable + i * 16;
		if (!head.Has(entry, 8)
			|| !decode(tilePlanes,
				(size_t)head.Long(42) + head.Long(entry + 4),
				head.Word(entry), head.Word(entry + 2), fBitmaps[i]))
			return false;
	}

	if (!open_planes(spriteData, (packed & 1) != 0, head.Long(4), 5, data))
		return false;
	Planes spritePlanes = { data, head.Long(4), 5 };
	fSprites.resize(spriteCount);
	for (uint32_t i = 0; i < spriteCount; i++) {
		if (!decode_sprite(head, spriteTable + i * kFacesPerSprite * 32,
				spritePlanes, head.Long(48), fSprites[i]))
			return false;
	}
	return true;
}


const Picture*
PictureSet::Letter(int32_t index) const
{
	return picture_at(fLetters, index);
}


const Picture*
PictureSet::Tile(int32_t index) const
{
	return picture_at(fTiles, index);
}


const Picture*
PictureSet::Bitmap(int32_t index) const
{
	return picture_at(fBitmaps, index);
}


const Picture*
PictureSet::Sprite(int32_t index) const
{
	return picture_at(fSprites, index);
}


}	// namespace TinRocket
